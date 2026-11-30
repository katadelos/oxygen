#ifndef OXYGEN_SIMULATOR_H
#define OXYGEN_SIMULATOR_H

#include <QJsonObject>
#include <QObject>
#include <QPointer>

class Application;
class QCommandLineParser;
class QQuickWindow;
class QHttpServerRequest;
class QHttpServerResponder;
class QSocketNotifier;

QString configurePreview(Application &app, const QCommandLineParser &parser);

// Drives the application's real Qt Quick scene and state through a loopback API.
class SimulatorServer final : public QObject
{
  public:
    SimulatorServer(Application &app, const QPointer<QQuickWindow> &window)
        : m_app(app), m_window(window)
    {
    }

    bool listen(quint16 port, QString *error = nullptr);
    bool startConsole(QString *error = nullptr);
    static quint16 port();
    QString saveScreenshot(const QString &path) const;

  private:
    void handleRequest(const QHttpServerRequest &request, QHttpServerResponder &responder);
    QJsonObject state() const;
    QJsonObject dispatch(const QJsonObject &request);
    QJsonObject resizeWindow(const QJsonObject &request);
    QJsonObject sendKey(const QJsonObject &request);
    QJsonObject tapWindow(const QJsonObject &request);
    void readConsole();
    static void consoleReply(const QJsonValue &id, const QJsonObject &result);
    QByteArray screenshot(QString &error) const;
    static void respond(QHttpServerResponder &responder,
                        int status,
                        const QByteArray &type,
                        const QByteArray &body);
    static void respondJson(QHttpServerResponder &responder, int status, const QJsonObject &body);

    struct Command;
    static const Command commands[];

    Application &m_app;
    const QPointer<QQuickWindow> &m_window;
    QSocketNotifier *m_console = nullptr;
    QByteArray m_consoleBuffer;
};

#endif
