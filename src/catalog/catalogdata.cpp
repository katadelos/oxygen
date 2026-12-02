#include "catalogdata.h"

#include "devices/kindleusb.h"
#include "unlockcatalog.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QVersionNumber>

#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <memory>

namespace
{
constexpr qint64 downloadLimit = 1024 * 1024;
constexpr qint64 expandedLimit = 4 * downloadLimit;
constexpr QLatin1StringView archiveRoot("oxygen-data-main/");
const QStringList fileNames{"app-catalog.json", "unlock-methods.json", "kindle-serials.json",
                            "ota-support.json"};
QJsonObject catalogs;

bool stringList(const QJsonValue &value)
{
    const auto list = value.toArray();
    return value.isArray() && std::all_of(list.begin(), list.end(), [](const QJsonValue &item) {
        return !item.toString().isEmpty();
    });
}

bool validRule(const QJsonObject &rule)
{
    if (!stringList(rule.value("models"))) {
        return false;
    }
    for (const auto *field : {"versions", "accepted", "denied"}) {
        const auto value = rule.value(field);
        if (value.isUndefined()) {
            continue;
        }
        const auto versions = value.toArray();
        if (!value.isArray() ||
            !std::all_of(versions.begin(), versions.end(), [](const QJsonValue &version) {
                return UnlockCatalog::firmwareValid(version.toString());
            })) {
            return false;
        }
    }
    if (rule.contains("versions")) {
        return !rule.contains("minimum") && !rule.contains("maximum");
    }
    const auto minimum = rule.value("minimum").toString();
    const auto maximum = rule.value("maximum").toString();
    return UnlockCatalog::firmwareValid(minimum) &&
           (!rule.contains("maximum") ||
            (UnlockCatalog::firmwareValid(maximum) &&
             QVersionNumber::fromString(minimum).normalized() <=
                 QVersionNumber::fromString(maximum).normalized()));
}

bool validMethod(const QJsonObject &method)
{
    for (const auto *field : {"offline", "resetsDevice", "enabled"}) {
        const auto value = method.value(field);
        if (!value.isUndefined() && !value.isBool()) {
            return false;
        }
    }
    const auto priority = method.value("automaticPriority");
    if (!priority.isUndefined() &&
        (!priority.isDouble() || priority.toDouble() != priority.toInt())) {
        return false;
    }
    const auto matches = method.value("matches").toArray();
    return !method.value("detail").toString().isEmpty() &&
           !method.value("tooling").toString().isEmpty() && method.value("matches").isArray() &&
           std::all_of(matches.begin(), matches.end(), [](const QJsonValue &match) {
               return validRule(match.toObject());
           });
}

bool validApp(const QJsonObject &app)
{
    for (const auto *field : {"category", "description", "glyph"}) {
        if (app.value(field).toString().isEmpty()) {
            return false;
        }
    }
    return stringList(app.value("platforms")) &&
           (!app.contains("minFirmware") ||
            UnlockCatalog::firmwareValid(app.value("minFirmware").toString()));
}

bool validCatalog(const QString &name, const QJsonObject &data)
{
    if (name == "kindle-serials.json") {
        return validKindleSerialCatalog(data);
    }
    if (name == "ota-support.json") {
        const auto models = data.value("models").toObject();
        return data.value("models").isObject() &&
               std::all_of(models.begin(), models.end(), [](const QJsonValue &model) {
                   return !model.toObject().value("status").toString().isEmpty();
               });
    }
    const bool apps = name == "app-catalog.json";
    const auto entries = data.value(apps ? "apps" : "methods");
    if (!entries.isArray()) {
        return false;
    }
    QSet<QString> ids;
    static const QRegularExpression identifier(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9_.+-]*\\z"));
    for (const auto &item : entries.toArray()) {
        const auto row = item.toObject();
        const auto id = row.value("id").toString();
        if (!identifier.match(id).hasMatch() || ids.contains(id) ||
            row.value("name").toString().isEmpty() || !(apps ? validApp(row) : validMethod(row))) {
            return false;
        }
        ids.insert(id);
    }
    return true;
}

QJsonObject readArchive(const QByteArray &bytes, QString &error)
{
    error = CatalogData::tr("The Oxygen catalog archive is damaged or incomplete.");
    const std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(),
                                                                        archive_read_free);
    if (bytes.isEmpty() || bytes.size() > downloadLimit || !reader ||
        archive_read_support_filter_gzip(reader.get()) != ARCHIVE_OK ||
        archive_read_support_format_tar(reader.get()) != ARCHIVE_OK ||
        archive_read_open_memory(reader.get(), bytes.constData(), size_t(bytes.size())) !=
            ARCHIVE_OK) {
        return {};
    }
    QJsonObject documents;
    qint64 expanded = 0;
    int count = 0;
    int status;
    archive_entry *entry = nullptr;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        const auto size = archive_entry_size(entry);
        if (++count > 256 || size < 0 || size > expandedLimit - expanded) {
            return {};
        }
        expanded += size;
        const auto path = QString::fromUtf8(archive_entry_pathname(entry));
        if (!path.startsWith(archiveRoot)) {
            continue;
        }
        const auto name = path.mid(archiveRoot.size());
        if (!fileNames.contains(name)) {
            continue;
        }
        if (documents.contains(name) || archive_entry_filetype(entry) != AE_IFREG ||
            archive_entry_hardlink(entry) || archive_entry_symlink(entry)) {
            return {};
        }
        QByteArray json(size, Qt::Uninitialized);
        if (archive_read_data(reader.get(), json.data(), size_t(size)) != size) {
            return {};
        }
        const auto document = QJsonDocument::fromJson(json).object();
        if (!validCatalog(name, document)) {
            error = CatalogData::tr("The catalog file %1 contains invalid data.").arg(name);
            return {};
        }
        documents.insert(name, document);
    }
    if (status != ARCHIVE_EOF || documents.size() != fileNames.size() ||
        archive_read_close(reader.get()) != ARCHIVE_OK) {
        return {};
    }
    error.clear();
    return documents;
}

void finishLoad(QNetworkReply &reply, QString &error)
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const auto cachePath = QDir(directory).filePath("catalogs.tar.gz");
    const auto status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (error.isEmpty() && (reply.error() != QNetworkReply::NoError || status != 200)) {
        qWarning().noquote() << "Oxygen catalog download failed:" << status << reply.errorString();
        error = CatalogData::tr(
            "Could not download the catalogs. Check your internet connection and try again.");
    }
    if (error.isEmpty()) {
        const auto bytes = reply.readAll();
        catalogs = readArchive(bytes, error);
        if (!catalogs.isEmpty()) {
            QSaveFile file(cachePath);
            if (directory.isEmpty() || !QDir().mkpath(directory) ||
                !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
                !file.commit()) {
                qWarning() << "Could not save the Oxygen catalog cache:" << file.errorString();
            }
            return;
        }
    }
    QFile cache(cachePath);
    if (!directory.isEmpty() && cache.open(QIODevice::ReadOnly)) {
        QString cacheError;
        catalogs = readArchive(cache.read(downloadLimit + 1), cacheError);
        if (!catalogs.isEmpty()) {
            qWarning().noquote() << "Using cached Oxygen catalogs after refresh failed:" << error;
            error.clear();
        } else {
            qWarning().noquote() << "Could not read the Oxygen catalog cache:" << cacheError;
        }
    }
}
} // namespace

void CatalogData::refresh()
{
    if (m_loading || !catalogs.isEmpty()) {
        return;
    }
    m_loading = true;
    if (!m_error.isEmpty()) {
        m_error.clear();
        emit errorChanged();
    }
    const QUrl url("https://codeload.github.com/katadelos/oxygen-data/tar.gz/refs/heads/main");
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::SameOriginRedirectPolicy);
    auto *reply = m_network.get(request);
    reply->setReadBufferSize(downloadLimit + 1);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (reply->bytesAvailable() > downloadLimit) {
            m_error = CatalogData::tr("The Oxygen catalog download exceeds its size limit.");
            reply->abort();
        }
    });
    QTimer::singleShot(10000, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (catalogs.isEmpty()) {
            finishLoad(*reply, m_error);
        }
        m_loading = false;
        if (m_error.isEmpty()) {
            emit ready();
        } else {
            emit errorChanged();
        }
    });
}

QJsonObject CatalogData::document(const QString &fileName)
{
    return catalogs.value(fileName).toObject();
}
