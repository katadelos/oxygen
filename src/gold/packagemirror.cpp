#include "packagemirror.h"

#include "appcatalog.h"
#include "downloadreply.h"
#include "support/httpserver.h"

#include <QCryptographicHash>
#include <QHash>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>

#include <memory>
#include <utility>

namespace
{
// Download to a temporary file and validate the complete package before serving
// it. Qt owns HTTP framing and bounded file-to-socket transfer; no partial or
// republished upstream package is exposed as a successful response.
class PackageRequest final : public QObject
{
  public:
    PackageRequest(QNetworkAccessManager &network,
                   const QUrl &url,
                   PackageMirror::Download package,
                   QHttpServerResponder &&responder,
                   QObject *parent)
        : QObject(parent), m_responder(std::move(responder)), m_package(std::move(package)),
          m_file(std::make_unique<QTemporaryFile>())
    {
        if (!m_file->open()) {
            reject(QHttpServerResponder::StatusCode::InsufficientStorage);
            return;
        }
        QNetworkRequest upstream(url);
        upstream.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                              QNetworkRequest::AlwaysNetwork);
        upstream.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        upstream.setTransferTimeout(DownloadTransferTimeoutMs);
        m_reply = network.get(upstream);
        m_reply->setReadBufferSize(DownloadReadBufferBytes);
        saveDownload(m_reply,
                     this,
                     *m_file,
                     m_package.size,
                     &m_hash,
                     [this](DownloadError error, QNetworkReply *) { finish(error); });
        m_cancellation.setInterval(1000);
        connect(&m_cancellation, &QTimer::timeout, this, [this] {
            if (m_responder.isResponseCanceled()) {
                reject(QHttpServerResponder::StatusCode::RequestTimeout);
            }
        });
        m_cancellation.start();
        QTimer::singleShot(
            1830000, this, [this] { reject(QHttpServerResponder::StatusCode::GatewayTimeout); });
    }

    QTemporaryFile *temporaryFile() const { return m_file.get(); }

    ~PackageRequest() override { cancelDownload(m_reply, this); }

    void reject(QHttpServerResponder::StatusCode status)
    {
        if (m_done) {
            return;
        }
        m_done = true;
        m_cancellation.stop();
        cancelDownload(m_reply, this);
        if (!m_responder.isResponseCanceled()) {
            m_responder.write(status);
        }
        deleteLater();
    }

  private:
    void finish(DownloadError error)
    {
        using Status = QHttpServerResponder::StatusCode;
        if (error == DownloadError::Write || error == DownloadError::Flush) {
            reject(Status::InsufficientStorage);
            return;
        }
        if (error != DownloadError::None || m_file->size() != m_package.size ||
            m_hash.result().toHex() != m_package.digest.toLatin1()) {
            reject(Status::BadGateway);
            return;
        }
        if (!m_file->seek(0)) {
            reject(Status::InsufficientStorage);
            return;
        }
        m_done = true;
        m_cancellation.stop();
        QHttpHeaders headers;
        headers.append("Content-Type", "application/octet-stream");
        headers.append("Connection", "close");
        m_responder.write(m_file.release(), headers);
        deleteLater();
    }

    QHttpServerResponder m_responder;
    PackageMirror::Download m_package;
    std::unique_ptr<QTemporaryFile> m_file;
    QPointer<QNetworkReply> m_reply;
    QTimer m_cancellation;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    bool m_done = false;
};

} // namespace

struct PackageCatalogue {
    QHash<QString, PackageMirror::Download> downloads;
    QMap<QString, QString> paths;
    QByteArray index;
    QString platform;
    QUrl root;
};

void PackageMirror::receive(const QHttpServerRequest &request, QHttpServerResponder &&responder)
{
    using Method = QHttpServerRequest::Method;
    using Status = QHttpServerResponder::StatusCode;
    if ((request.method() != Method::Get && request.method() != Method::Head) ||
        request.url().hasQuery() || !request.body().isEmpty()) {
        responder.write(Status::BadRequest);
        return;
    }
    const auto relative = request.url().path(QUrl::FullyDecoded).mid(m_prefix.size());
    QHttpHeaders headers;
    headers.append("Content-Type", "application/octet-stream");
    headers.append("Connection", "close");
    if (relative == m_catalogue->platform + "/Packages") {
        if (request.method() == Method::Head) {
            HttpServer::writeHead(responder, headers, m_catalogue->index.size());
        } else {
            responder.write(m_catalogue->index, headers);
        }
        return;
    }
    const auto entry = m_catalogue->downloads.constFind(relative);
    if (entry == m_catalogue->downloads.cend()) {
        responder.write(Status::NotFound);
        return;
    }
    if (request.method() == Method::Head) {
        HttpServer::writeHead(responder, headers, entry->size);
        return;
    }
    if (m_activePackages >= 2) {
        responder.write(Status::ServiceUnavailable);
        return;
    }
    const auto name = entry->name;
    auto *transfer = new PackageRequest(
        m_network, m_catalogue->root.resolved(QUrl(relative)), *entry, std::move(responder), this);
    ++m_activePackages;
    // Keep the slot while Qt sends the verified file as well as during
    // download, bounding temporary storage to two IPKs.
    connect(transfer->temporaryFile(), &QObject::destroyed, this, [this] { --m_activePackages; });
    emit progress(tr("Installing %1 from the package feed…").arg(name));
}

PackageMirror::PackageMirror(QObject *parent) : QObject(parent), m_network(this)
{
}

PackageMirror::~PackageMirror()
{
    stop();
}

PackageMirror::Download PackageMirror::package(const QString &name) const
{
    if (!m_catalogue) {
        return {};
    }
    return m_catalogue->downloads.value(m_catalogue->paths.value(name));
}

void PackageMirror::stop()
{
    HttpServer::instance().removeRoutes(this);
    for (auto *child : children()) {
        if (auto *request = dynamic_cast<PackageRequest *>(child)) {
            request->reject(QHttpServerResponder::StatusCode::ServiceUnavailable);
        }
    }
    cancelDownload(m_reply, this);
}

void PackageMirror::prepare(const QString &platform, const QString &upstreamUrl, Prepared done)
{
    stop();
    const auto root = OpkgIndex::feedRoot(QUrl(upstreamUrl, QUrl::StrictMode));
    if (root.isEmpty()) {
        m_catalogue.reset();
        done({},
             tr("The app upstream URL must be an HTTP or HTTPS directory without credentials, "
                "a query or a fragment."));
        return;
    }
    if (!AppCatalog::isSupportedPlatform(platform)) {
        m_catalogue.reset();
        done({}, tr("Could not prepare app downloads for this Kindle."));
        return;
    }
    if (m_catalogue && m_catalogue->platform == platform && m_catalogue->root == root &&
        m_catalogueAge.isValid() && m_catalogueAge.elapsed() < 60000) {
        done(m_catalogue->paths.keys(), {});
        return;
    }
    refresh(platform, root, std::move(done));
}

QString PackageMirror::start(const QString &session)
{
    stop();
    if (!m_catalogue) {
        return tr("Could not prepare app downloads for this Kindle.");
    }
    m_prefix = '/' + session + '/';
    auto &server = HttpServer::instance();
    QString error;
    if (!server.listen(0, &error)) {
        return tr("Could not serve the package feed over USB: %1").arg(error);
    }
    server.addRoute(this,
                    m_prefix,
                    [this](const QHttpServerRequest &request, QHttpServerResponder &&responder) {
                        receive(request, std::move(responder));
                    });
    return {};
}

void PackageMirror::refresh(const QString &platform, const QUrl &root, Prepared done)
{
    m_catalogue.reset();
    emit progress(tr("Refreshing the app catalogue…"));
    OpkgIndex::fetch(m_network,
                     this,
                     m_reply,
                     root,
                     platform,
                     [this, platform, root, done = std::move(done)](
                         QNetworkReply *, const QByteArray &bytes, QString error) {
                         auto catalogue = std::make_unique<PackageCatalogue>();
                         QList<Download> packages;
                         if (error.isEmpty()) {
                             packages = OpkgIndex::parse(bytes, platform, error, &catalogue->index);
                         }
                         if (!error.isEmpty()) {
                             done({}, error);
                             return;
                         }
                         if (packages.isEmpty()) {
                             done({}, tr("No apps were found in the catalogue."));
                             return;
                         }
                         catalogue->platform = platform;
                         catalogue->root = root;
                         catalogue->downloads.reserve(packages.size());
                         for (auto &package : packages) {
                             const auto path = platform + '/' + package.filename;
                             if (!package.validDownload() || catalogue->downloads.contains(path)) {
                                 done({}, tr("The app catalogue contains an invalid download."));
                                 return;
                             }
                             if (package.architecture == platform ||
                                 !catalogue->paths.contains(package.name)) {
                                 catalogue->paths.insert(package.name, path);
                             }
                             catalogue->downloads.emplace(path, std::move(package));
                         }
                         m_catalogue = std::move(catalogue);
                         m_catalogueAge.restart();
                         done(m_catalogue->paths.keys(), {});
                     });
}
