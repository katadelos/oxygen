#include "catalogdata.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

#include <archive.h>
#include <archive_entry.h>
#include <memory>

namespace
{
constexpr qint64 downloadLimit = 1024 * 1024;
constexpr qint64 expandedLimit = 4 * downloadLimit;
constexpr QLatin1StringView archiveRoot("oxygen-data-main/");
QJsonObject catalogs;
} // namespace

QJsonObject CatalogData::readArchive(const QByteArray &bytes, QString &error)
{
    error = CatalogData::tr("The Oxygen catalog archive is damaged or incomplete.");
    const QStringList fileNames{"app-catalog.json", "unlock-methods.json", "kindle-serials.json",
                                "ota-support.json", "recipes/prepare.json", "recipes/setup.json",
                                "recipes/tools.json"};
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
        if (!fileNames.contains(name) &&
            !(name.startsWith("recipes/unlocks/") && name.endsWith(".json"))) {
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
        if (!validDocument(name, document)) {
            error = CatalogData::tr("The catalog file %1 contains invalid data.").arg(name);
            return {};
        }
        documents.insert(name, document);
    }
    if (status != ARCHIVE_EOF || archive_read_close(reader.get()) != ARCHIVE_OK) {
        return {};
    }
    QSet<QString> expected(fileNames.begin(), fileNames.end());
    const auto methods = documents.value("unlock-methods.json").toObject().value("methods").toArray();
    for (const auto &method : methods) {
        expected.insert("recipes/unlocks/" + method.toObject().value("id").toString() + ".json");
    }
    if (methods.isEmpty() || documents.size() != expected.size()) {
        return {};
    }
    for (const auto &name : expected) {
        if (!documents.contains(name)) {
            return {};
        }
    }
    error.clear();
    return documents;
}

void CatalogData::finishLoad(QNetworkReply &reply)
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const auto cachePath = QDir(directory).filePath("catalogs.tar.gz");
    const auto status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (m_error.isEmpty() && (reply.error() != QNetworkReply::NoError || status != 200)) {
        qWarning().noquote() << "Oxygen catalog download failed:" << status << reply.errorString();
        m_error = tr(
            "Could not download the catalogs. Check your internet connection and try again.");
    }
    if (m_error.isEmpty()) {
        const auto bytes = reply.readAll();
        catalogs = readArchive(bytes, m_error);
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
            qWarning().noquote() << "Using cached Oxygen catalogs after refresh failed:" << m_error;
            m_error.clear();
        } else {
            qWarning().noquote() << "Could not read the Oxygen catalog cache:" << cacheError;
        }
    }
}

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
            finishLoad(*reply);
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
