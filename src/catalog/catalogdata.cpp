#include "catalogdata.h"

#include "gold/downloadreply.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QReadWriteLock>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrentRun>

#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <memory>

namespace
{
constexpr qint64 downloadLimit = 1024 * 1024;
constexpr qint64 expandedLimit = 4 * downloadLimit;
constexpr QLatin1StringView archiveRoot("oxygen-data-main/");
QJsonObject catalogs;
QReadWriteLock catalogLock;

QString deviceCatalogCache()
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return directory.isEmpty() ? QString{} : QDir(directory).filePath("catalogs.tar.gz");
}
} // namespace

QJsonObject CatalogData::readArchive(const QByteArray &bytes, QString &error)
{
    error = CatalogData::tr("The Oxygen catalog archive is damaged or incomplete.");
    static const QStringList fileNames{"unlock-methods.json",
                                       "kindle-serials.json",
                                       "ota-support.json",
                                       "recipes/prepare.json",
                                       "recipes/setup.json",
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
    const auto methods =
        documents.value("unlock-methods.json").toObject().value("methods").toArray();
    const auto hasDocument = [&](const QString &name) {
        return documents.contains(name);
    };
    const auto hasRecipe = [&](const QJsonValue &method) {
        return hasDocument("recipes/unlocks/" + method.toObject().value("id").toString() + ".json");
    };
    if (methods.isEmpty() || documents.size() != fileNames.size() + methods.size() ||
        !std::all_of(fileNames.cbegin(), fileNames.cend(), hasDocument) ||
        !std::all_of(methods.begin(), methods.end(), hasRecipe)) {
        return {};
    }
    error.clear();
    return documents;
}

CatalogData::~CatalogData()
{
    cancelDownload(m_reply, this);
}

CatalogData::LoadResult
CatalogData::loadArchive(const QByteArray &bytes, QString error, const QString &cachePath)
{
    LoadResult result{{}, std::move(error)};
    if (result.error.isEmpty()) {
        result.documents = readArchive(bytes, result.error);
    }
    if (cachePath.isEmpty()) {
        return result;
    }

    if (!result.documents.isEmpty()) {
        QSaveFile file(cachePath);
        if (!QDir().mkpath(QFileInfo(cachePath).absolutePath()) ||
            !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
            !file.commit()) {
            qWarning() << "Could not save the Oxygen catalog cache:" << file.errorString();
        }
        return result;
    }

    QFile cache(cachePath);
    if (cache.open(QIODevice::ReadOnly)) {
        QString cacheError;
        result.documents = readArchive(cache.read(downloadLimit + 1), cacheError);
        if (result.documents.isEmpty()) {
            qWarning().noquote() << "Could not read the Oxygen catalog cache:" << cacheError;
        } else {
            qWarning().noquote() << "Using cached Oxygen catalogs after refresh failed:"
                                 << result.error;
            result.error.clear();
        }
    }
    return result;
}

void CatalogData::refresh()
{
    if (m_loading || available()) {
        return;
    }
    m_loading = true;
    m_error.clear();
    emit changed();
    const auto overrideUrl = qEnvironmentVariable("OXYGEN_CATALOG_URL");
    const QUrl url(
        overrideUrl.isEmpty()
            ? QStringLiteral(
                  "https://codeload.github.com/katadelos/oxygen-data/tar.gz/refs/heads/main")
            : overrideUrl,
        QUrl::StrictMode);
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::SameOriginRedirectPolicy);
    m_reply = m_network.get(request);
    QTimer::singleShot(10000, m_reply, &QNetworkReply::abort);
    // A local development server has its own catalogue and never replaces the production cache.
    const auto cachePath = overrideUrl.isEmpty() ? deviceCatalogCache() : QString{};
    readDownload(
        m_reply, this, downloadLimit, [this, cachePath](QNetworkReply *reply, QByteArray bytes) {
            QString error;
            if (bytes.size() > downloadLimit) {
                error = tr("The Oxygen catalog download exceeds its size limit.");
            } else if (reply->error() != QNetworkReply::NoError ||
                       reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
                qWarning().noquote() << "Oxygen catalog download failed:" << reply->errorString();
                error = tr("Could not download the catalogs. Check your internet connection and "
                           "try again.");
            }
            QtConcurrent::run(
                &CatalogData::loadArchive, std::move(bytes), std::move(error), cachePath)
                .then(this, [this](LoadResult result) {
                    m_loading = false;
                    m_error = std::move(result.error);
                    if (!result.documents.isEmpty()) {
                        {
                            const QWriteLocker locker(&catalogLock);
                            catalogs = std::move(result.documents);
                        }
                        emit ready();
                    }
                    emit changed();
                });
        });
}

QJsonObject CatalogData::document(const QString &fileName)
{
    const QReadLocker locker(&catalogLock);
    return catalogs.value(fileName).toObject();
}

bool CatalogData::available()
{
    const QReadLocker locker(&catalogLock);
    return !catalogs.isEmpty();
}
