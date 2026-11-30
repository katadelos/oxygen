#include "httpserver.h"

#include <QCoreApplication>
#include <QHttpServerConfiguration>
#include <QThread>

namespace
{
// Qt's byte-array/status responders always set Content-Length from the body.
// A non-sequential device supplies HEAD's representation size without storing
// or sending its body; Qt still owns all HTTP framing and device lifetime.
class HeadContent final : public QIODevice
{
  public:
    explicit HeadContent(qint64 size) : m_size(size) { open(QIODevice::ReadOnly); }

    qint64 size() const override { return m_size; }

    bool atEnd() const override { return true; }

  private:
    qint64 readData(char *, qint64) override { return 0; }

    qint64 writeData(const char *, qint64) override { return -1; }

    qint64 m_size;
};
} // namespace

void HttpServer::writeHead(QHttpServerResponder &responder,
                           const QHttpHeaders &headers,
                           qint64 size)
{
    responder.write(new HeadContent(size), headers);
}

HttpServer &HttpServer::instance()
{
    Q_ASSERT(QCoreApplication::instance());
    Q_ASSERT(QThread::currentThread() == QCoreApplication::instance()->thread());
    static auto *service = new HttpServer(QCoreApplication::instance());
    return *service;
}

HttpServer::HttpServer(QObject *parent) : QObject(parent), m_server(this)
{
    auto configuration = m_server.configuration();
    configuration.setMaximumBodySize(64LL * 1024);
    configuration.setMaximumTotalHeaderSize(16LL * 1024);
    configuration.setMaximumHeaderFieldSize(8LL * 1024);
    configuration.setMaximumHeaderFieldCount(100);
    configuration.setMaximumUrlSize(8LL * 1024);
    configuration.setKeepAliveTimeout(std::chrono::seconds(5));
    m_server.setConfiguration(configuration);
    m_server.setMissingHandler(
        this, [this](const QHttpServerRequest &request, QHttpServerResponder &responder) {
            dispatch(request, std::move(responder));
        });
}

bool HttpServer::listen(quint16 requestedPort, QString *error)
{
    if (m_listener) {
        if (!requestedPort || requestedPort == port()) {
            return true;
        }
        if (error) {
            *error = tr("The shared HTTP server is already listening on port %1.").arg(port());
        }
        return false;
    }
    auto *listener = new QTcpServer(&m_server);
    if (!listener->listen(QHostAddress::LocalHost, requestedPort) || !m_server.bind(listener)) {
        if (error) {
            *error = listener->errorString();
        }
        delete listener;
        return false;
    }
    m_listener = listener;
    return true;
}

quint16 HttpServer::port() const
{
    return m_listener ? m_listener->serverPort() : 0;
}

void HttpServer::addRoute(QObject *owner, const QString &prefix, Handler handler)
{
    Q_ASSERT(owner && owner->thread() == thread());
    Q_ASSERT(prefix.startsWith('/'));
    m_routes.removeIf(
        [&](const Route &route) { return route.owner == owner && route.prefix == prefix; });
    m_routes.append({owner, prefix, std::move(handler)});
    connect(owner, &QObject::destroyed, this, &HttpServer::removeRoutes, Qt::UniqueConnection);
}

void HttpServer::removeRoutes(QObject *owner)
{
    m_routes.removeIf([owner](const Route &route) { return !route.owner || route.owner == owner; });
}

void HttpServer::dispatch(const QHttpServerRequest &request, QHttpServerResponder &&responder)
{
    using Status = QHttpServerResponder::StatusCode;
    const QString path = request.url().path(QUrl::FullyDecoded);
    const Route *selected = nullptr;
    for (const auto &route : m_routes) {
        if (route.owner && path.startsWith(route.prefix) &&
            (!selected || route.prefix.size() > selected->prefix.size())) {
            selected = &route;
        }
    }
    if (!selected) {
        responder.write(Status::NotFound);
        return;
    }
    if (!request.remoteAddress().isLoopback() || request.headers().contains("Origin")) {
        responder.write(Status::Forbidden);
        return;
    }
    // A handler may unregister itself as part of a command such as disconnect.
    const auto handler = selected->handler;
    handler(request, std::move(responder));
}
