#ifndef OXYGEN_HTTP_SERVER_H
#define OXYGEN_HTTP_SERVER_H

#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponder>
#include <QPointer>
#include <QTcpServer>

#include <functional>

// The simulator and SSH-forwarded package feed share a loopback listener.
class HttpServer final : public QObject
{
    Q_OBJECT
  public:
    using Handler = std::function<void(const QHttpServerRequest &, QHttpServerResponder &&)>;

    static HttpServer &instance();
    bool listen(quint16 port = 0, QString *error = nullptr);
    quint16 port() const;
    void addRoute(QObject *owner, const QString &prefix, Handler handler);
    void removeRoutes(QObject *owner);
    static void
    writeHead(QHttpServerResponder &responder, const QHttpHeaders &headers, qint64 size);

  private:
    explicit HttpServer(QObject *parent);
    void dispatch(const QHttpServerRequest &request, QHttpServerResponder &&responder);

    struct Route {
        QPointer<QObject> owner;
        QString prefix;
        Handler handler;
    };

    QHttpServer m_server;
    QTcpServer *m_listener = nullptr;
    QList<Route> m_routes;
};

#endif
