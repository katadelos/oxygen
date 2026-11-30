#include "koreaderdownload.h"

#include "appcatalog.h"
#include "downloadreply.h"
// Adapted from K2 conventions; see assets/notices/k2/LICENSE and UPSTREAM.md.

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtConcurrent>

#include <archive.h>
#include <archive_entry.h>
#include <cstring>
#include <memory>

namespace
{
constexpr qint64 downloadLimit = 256LL * 1024 * 1024;
constexpr qint64 expandedLimit = 512LL * 1024 * 1024;
constexpr QLatin1StringView luaJitPath("koreader/luajit");
constexpr QLatin1StringView revisionPath("koreader/git-rev");
constexpr QLatin1StringView zipName("koreader.zip");

struct Inspection {
    QString error;
    qint64 unpacked = 0;
};

bool safeEntry(archive_entry *entry, const QString &name)
{
    const auto type = archive_entry_filetype(entry);
    return !name.isEmpty() && name != "." && name != ".." && !name.startsWith("../") &&
           !name.contains('\\') && !name.contains(QChar::Null) && !QDir::isAbsolutePath(name) &&
           QDir::cleanPath(name) == name && (type == AE_IFREG || type == AE_IFDIR) &&
           (name != "koreader" || type == AE_IFDIR) && !archive_entry_symlink(entry) &&
           !archive_entry_hardlink(entry) && !(archive_entry_perm(entry) & 07000) &&
           !archive_entry_is_encrypted(entry) && archive_entry_size(entry) >= 0 &&
           archive_entry_size(entry) <= expandedLimit;
}

bool matchesEntry(
    archive *zip, const QString &name, qint64 size, const QString &version, const QString &platform)
{
    if (name == revisionPath) {
        char text[256];
        return size <= qint64(sizeof(text)) && archive_read_data(zip, text, size_t(size)) == size &&
               QString::fromUtf8(text, size).trimmed() == version;
    }
    if (name == luaJitPath) {
        unsigned char elf[40];
        return archive_read_data(zip, elf, sizeof(elf)) == sizeof(elf) &&
               std::memcmp(elf, "\177ELF", 4) == 0 && elf[4] == 1 && elf[5] == 1 && elf[18] == 40 &&
               elf[19] == 0 && bool(elf[37] & 4) == (platform == AppCatalog::KindleHF);
    }
    return true;
}

Inspection inspectArchive(const QString &path, const QString &version, const QString &platform)
{
    const auto invalid = QObject::tr("The KOReader archive is invalid or could not be prepared.");
    const std::unique_ptr<archive, decltype(&archive_read_free)> zip(archive_read_new(),
                                                                     archive_read_free);
    if (!zip || archive_read_support_format_zip_seekable(zip.get()) != ARCHIVE_OK ||
        archive_read_open_filename(zip.get(), QFile::encodeName(path).constData(), 65536) !=
            ARCHIVE_OK) {
        return {invalid};
    }

    QSet<QString> names;
    QSet<QString> required{"koreader/koreader.sh", "koreader/reader.lua", luaJitPath, revisionPath};
    qint64 unpacked = 0;
    archive_entry *entry = nullptr;
    int status = ARCHIVE_FATAL;
    while ((status = archive_read_next_header(zip.get(), &entry)) == ARCHIVE_OK) {
        QString name = QString::fromUtf8(archive_entry_pathname(entry));
        if (name.endsWith('/')) {
            name.chop(1);
        }
        const auto folded = name.toCaseFolded();
        if (names.size() >= 20000 || names.contains(folded) || !safeEntry(entry, name)) {
            return {QObject::tr("The KOReader archive contains an unsafe entry: %1").arg(name)};
        }
        names.insert(folded);
        const auto size = archive_entry_size(entry);
        unpacked += size;
        if (unpacked > expandedLimit || !matchesEntry(zip.get(), name, size, version, platform)) {
            return {invalid};
        }
        if (size > 0 && archive_entry_filetype(entry) == AE_IFREG) {
            required.remove(name);
        }
    }
    if (status != ARCHIVE_EOF || !required.isEmpty() ||
        archive_read_close(zip.get()) != ARCHIVE_OK) {
        return {invalid};
    }
    return {{}, unpacked};
}

} // namespace

KOReaderDownload::KOReaderDownload(QObject *parent) : QObject(parent)
{
}

void KOReaderDownload::cancel()
{
    cancelDownload(m_reply, this);
    m_temporary.reset();
}

void KOReaderDownload::start(const QString &platform, const QString &directory)
{
    cancel();
    if (!AppCatalog::isSupportedPlatform(platform)) {
        emit failed(tr("KOReader is unavailable for this Kindle architecture."));
        return;
    }
    if (!m_network.cache()) {
        auto *cache = new QNetworkDiskCache(&m_network);
        cache->setCacheDirectory(
            QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                .filePath("http/koreader"));
        cache->setMaximumCacheSize(512LL * 1024 * 1024);
        m_network.setCache(cache);
    }
    m_platform = platform;
    m_directory = directory;
    emit progress(tr("Finding the latest KOReader release…"));
    const QUrl url("https://api.github.com/repos/koreader/koreader/releases/latest");
    request(url, true);
    constexpr qsizetype metadataLimit = 4LL * 1024 * 1024;
    readDownload(
        m_reply, this, metadataLimit, [this, url](QNetworkReply *reply, const QByteArray &data) {
            if (reply->error() != QNetworkReply::NoError || data.size() > metadataLimit) {
                emit failed(tr("KOReader download failed: %1")
                                .arg(data.size() > metadataLimit
                                         ? tr("archive exceeds the size limit")
                                         : reply->errorString()));
                return;
            }
            readRelease(data, url, reply->url());
        });
}

void KOReaderDownload::request(const QUrl &url, bool metadata)
{
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, true);
    request.setRawHeader("User-Agent", "Oxygen");
    request.setRawHeader("Accept",
                         metadata ? "application/vnd.github+json" : "application/octet-stream");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(DownloadTransferTimeoutMs);
    m_reply = m_network.get(request);
    m_reply->setReadBufferSize(DownloadReadBufferBytes);
}

void KOReaderDownload::discardCached(const QUrl &url, const QUrl &resolvedUrl)
{
    m_network.cache()->remove(url);
    if (resolvedUrl != url) {
        m_network.cache()->remove(resolvedUrl);
    }
}

void KOReaderDownload::readRelease(const QByteArray &data, const QUrl &url, const QUrl &resolvedUrl)
{
    const auto release = QJsonDocument::fromJson(data).object();
    m_version = release.value("tag_name").toString();
    if (!QRegularExpression("^v[0-9]{4}\\.[0-9]{2}(?:\\.[0-9]+)?$").match(m_version).hasMatch() ||
        release.value("prerelease").toBool() || release.value("draft").toBool()) {
        discardCached(url, resolvedUrl);
        emit failed(tr("GitHub returned an unexpected KOReader release."));
        return;
    }
    const auto platform = m_platform == AppCatalog::Kindle5 ? QStringLiteral("kindle") : m_platform;
    const QString filename = "koreader-" + platform + '-' + m_version + ".zip";
    QJsonObject selected;
    for (const auto &asset : release.value("assets").toArray()) {
        if (asset.toObject().value("name").toString() == filename) {
            selected = asset.toObject();
        }
    }
    const QUrl assetUrl(selected.value("browser_download_url").toString());
    m_size = selected.value("size").toInteger();
    const QString digest = selected.value("digest").toString();
    if (assetUrl != QUrl("https://github.com/koreader/koreader/releases/download/" + m_version +
                         '/' + filename) ||
        m_size <= 0 || m_size > downloadLimit ||
        !QRegularExpression("^sha256:[0-9a-f]{64}$").match(digest).hasMatch()) {
        discardCached(url, resolvedUrl);
        emit failed(tr("The official KOReader release has no verified download for this Kindle."));
        return;
    }
    m_digest = digest.mid(7);
    downloadArchive(assetUrl);
}

void KOReaderDownload::downloadArchive(const QUrl &url)
{
    if (!QDir().mkpath(m_directory)) {
        emit failed(QObject::tr("Could not create the local app cache."));
        return;
    }
    auto directory = std::make_shared<QTemporaryDir>(QDir(m_directory).filePath("koreader-XXXXXX"));
    auto file = std::make_shared<QFile>(directory->filePath(zipName));
    if (!directory->isValid() || !file->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        emit failed(QObject::tr("Could not create the local app cache."));
        return;
    }
    m_temporary = directory;
    request(url, false);
    connect(m_reply,
            &QNetworkReply::downloadProgress,
            this,
            [this, reply = m_reply](qint64 received, qint64 total) {
                if (!reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool()) {
                    emit progress(total > 0 ? tr("Downloading KOReader on this computer · %1%")
                                                  .arg(received * 100 / total)
                                            : tr("Downloading KOReader on this computer…"));
                }
            });
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    saveDownload(m_reply,
                 this,
                 *file,
                 m_size,
                 hash.get(),
                 [this, file, hash, url](DownloadError error, QNetworkReply *reply) {
                     file->close();
                     if (error == DownloadError::Network) {
                         emit failed(tr("KOReader download failed: %1").arg(reply->errorString()));
                         return;
                     }
                     if (error == DownloadError::Write || error == DownloadError::Flush) {
                         emit failed(QObject::tr(
                             "The KOReader archive is invalid or could not be prepared."));
                         return;
                     }
                     if (error == DownloadError::TooLarge || file->size() != m_size ||
                         hash->result().toHex() != m_digest.toLatin1()) {
                         discardCached(url, reply->url());
                         emit failed(tr("The KOReader download did not match the official release. "
                                        "Retry the download."));
                         return;
                     }
                     checkArchive(url, reply->url());
                 });
}

void KOReaderDownload::checkArchive(const QUrl &url, const QUrl &resolvedUrl)
{
    const auto directory = m_temporary;
    auto *watcher = new QFutureWatcher<Inspection>(this);
    connect(watcher,
            &QFutureWatcher<Inspection>::finished,
            this,
            [this, watcher, directory, url, resolvedUrl] {
                const auto result = watcher->result();
                watcher->deleteLater();
                if (m_temporary != directory) {
                    return;
                }
                if (!result.error.isEmpty()) {
                    discardCached(url, resolvedUrl);
                    emit failed(result.error);
                    return;
                }
                emit ready(directory->filePath(zipName), m_version, m_digest, result.unpacked);
            });
    watcher->setFuture(QtConcurrent::run([directory, version = m_version, platform = m_platform] {
        return inspectArchive(directory->filePath(zipName), version, platform);
    }));
    emit progress(tr("Preparing KOReader for transfer…"));
}
