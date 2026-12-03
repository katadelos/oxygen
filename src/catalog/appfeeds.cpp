#include "appfeeds.h"

#include "appcatalog.h"
#include "gold/downloadreply.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrentRun>

#include <array>
#include <utility>

namespace
{
constexpr std::array platforms{AppCatalog::Kindle5, AppCatalog::KindlePW2, AppCatalog::KindleHF};

QString cacheDirectory(const QUrl &root)
{
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cache.isEmpty()) {
        return {};
    }
    const auto source =
        QCryptographicHash::hash(root.toEncoded(), QCryptographicHash::Sha256).toHex();
    return QDir(cache).filePath("app-feeds/" + QString::fromLatin1(source));
}

AppFeeds::Indexes readCache(const QString &directory)
{
    AppFeeds::Indexes indexes;
    for (const auto arch : platforms) {
        const QString platform(arch);
        QFile file(QDir(directory).filePath(platform));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        auto bytes = file.read(OpkgIndex::sizeLimit + 1);
        if (bytes.size() > OpkgIndex::sizeLimit || file.error() != QFileDevice::NoError) {
            continue;
        }
        QString error;
        auto packages = OpkgIndex::parse(bytes, platform, error);
        if (error.isEmpty()) {
            indexes.insert(platform, {std::move(bytes), std::move(packages), {}});
        }
    }
    return indexes;
}

struct LoadedIndex {
    AppFeeds::Index index;
    QString error;
};

LoadedIndex parseAndSave(const QString &directory, const QString &platform, QByteArray bytes,
                         QByteArray etag)
{
    LoadedIndex result;
    result.index.packages = OpkgIndex::parse(bytes, platform, result.error);
    if (!result.error.isEmpty()) {
        return result;
    }
    if (!directory.isEmpty()) {
        const QDir cache(directory);
        QSaveFile file(cache.filePath(platform));
        if (!cache.mkpath(".") || !file.open(QIODevice::WriteOnly) ||
            file.write(bytes) != bytes.size() || !file.commit()) {
            qWarning() << "Could not save the package index for" << platform << file.errorString();
        }
    }
    result.index.bytes = std::move(bytes);
    result.index.etag = std::move(etag);
    return result;
}
} // namespace

AppFeeds::AppFeeds(QObject *parent)
    : QObject(parent),
      m_root(OpkgIndex::feedRoot(QUrl(
          qEnvironmentVariable("OXYGEN_FEED_URL", "https://katadelos.github.io/eink-opkg-beta/"),
          QUrl::StrictMode))),
      m_cacheDirectory(m_root.isEmpty() ? QString{} : cacheDirectory(m_root))
{
}

AppFeeds::~AppFeeds()
{
    for (auto &reply : m_pending) {
        cancelDownload(reply, this);
    }
}

void AppFeeds::updateIndex(const QString &platform, QByteArray bytes, QByteArray etag)
{
    auto previous = m_indexes.find(platform);
    if (previous != m_indexes.end() && previous->bytes == bytes) {
        previous->etag = std::move(etag);
        finishIndex(platform, {});
        return;
    }
    QtConcurrent::run(parseAndSave, m_cacheDirectory, platform, std::move(bytes), std::move(etag))
        .then(this, [this, platform](LoadedIndex result) {
            if (result.error.isEmpty()) {
                m_indexes[platform] = std::move(result.index);
                emit indexesChanged();
            }
            finishIndex(platform, result.error);
        });
}

void AppFeeds::finishIndex(const QString &platform, const QString &error)
{
    m_pending.remove(platform);
    if (!error.isEmpty()) {
        qWarning().noquote() << "Could not refresh package feed" << platform << error;
        m_failed.append(platform);
        m_failed.sort();
    }
    if (!error.isEmpty() || !loading()) {
        emit statusChanged();
    }
}

void AppFeeds::refresh()
{
    if (loading()) {
        return;
    }
    m_failed.clear();
    if (m_root.isEmpty()) {
        emit statusChanged();
        return;
    }

    if (m_cache == Cache::Unread && !m_cacheDirectory.isEmpty() &&
        QDir(m_cacheDirectory).exists()) {
        m_cache = Cache::Reading;
        QtConcurrent::run(readCache, m_cacheDirectory).then(this, [this](Indexes cached) {
            m_cache = Cache::Ready;
            m_indexes = std::move(cached);
            requestIndexes();
            if (!m_indexes.isEmpty()) {
                emit indexesChanged();
            }
        });
    } else {
        m_cache = Cache::Ready;
        requestIndexes();
    }
    emit statusChanged();
}

void AppFeeds::requestIndexes()
{
    for (const auto arch : platforms) {
        const QString platform(arch);
        const auto previous = m_indexes.constFind(platform);
        const auto etag = previous == m_indexes.cend() ? QByteArray{} : previous->etag;
        OpkgIndex::fetch(
            m_network,
            this,
            m_pending[platform],
            m_root,
            platform,
            [this, platform](QNetworkReply *reply, QByteArray bytes, const QString &error) {
                if (error.isEmpty() &&
                    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
                    updateIndex(platform, std::move(bytes), reply->rawHeader("ETag"));
                } else {
                    finishIndex(platform, error);
                }
            },
            etag);
    }
}

QString AppFeeds::error() const
{
    if (m_root.isEmpty()) {
        return tr("The package feed address must be an HTTP or HTTPS directory.");
    }
    if (m_failed.isEmpty()) {
        return {};
    }
    auto message = tr("Could not refresh package indexes for %1.").arg(m_failed.join(", "));
    QStringList saved;
    for (const auto &platform : m_failed) {
        if (m_indexes.contains(platform)) {
            saved.append(platform);
        }
    }
    if (!saved.isEmpty()) {
        message += ' ' + tr("Showing saved packages for %1.").arg(saved.join(", "));
    }
    return message;
}
