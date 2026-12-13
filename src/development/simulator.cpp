#include "simulator.h"

#include "app/application.h"
#include "support/httpserver.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QHttpHeaders>
#include <QHttpServerRequest>
#include <QHttpServerResponder>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QUrl>

#include <cerrno>
#include <cmath>
#include <cstdio>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace
{
constexpr qsizetype maxBody = 64LL * 1024;

QJsonObject failure(const QString &message)
{
    return {{"ok", false}, {"error", message}};
}

void polishItems(QQuickItem *item)
{
    item->ensurePolished();
    const auto children = item->childItems();
    for (auto *child : children) {
        polishItems(child);
    }
}
} // namespace

bool SimulatorServer::listen(quint16 port, QString *error)
{
    auto &server = HttpServer::instance();
    server.removeRoutes(this);
    for (const auto *path : {"/health", "/state", "/screenshot", "/action"}) {
        server.addRoute(
            this,
            QString::fromLatin1(path),
            [this](const QHttpServerRequest &request, QHttpServerResponder &&responder) {
                handleRequest(request, responder);
            });
    }
    return server.listen(port, error);
}

quint16 SimulatorServer::port()
{
    return HttpServer::instance().port();
}

bool SimulatorServer::startConsole(QString *error)
{
#ifdef Q_OS_UNIX
    Q_UNUSED(error);
    if (m_console) {
        return true;
    }
    m_console = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_console, &QSocketNotifier::activated, this, [this] { readConsole(); });
    return true;
#else
    if (error)
        *error = "The stdin console requires macOS or Linux; use the HTTP API on Windows";
    return false;
#endif
}

void SimulatorServer::readConsole()
{
#ifdef Q_OS_UNIX
    char bytes[4096];
    const auto count = ::read(STDIN_FILENO, bytes, sizeof(bytes));
    if (count <= 0) {
        if (count == 0 || (errno != EINTR && errno != EAGAIN)) {
            m_console->setEnabled(false);
        }
        return;
    }
    m_consoleBuffer.append(bytes, count);
    qsizetype end;
    while ((end = m_consoleBuffer.indexOf('\n')) >= 0) {
        const auto line = m_consoleBuffer.left(end).trimmed();
        m_consoleBuffer.remove(0, end + 1);
        if (line.isEmpty()) {
            continue;
        }
        if (line.size() > maxBody) {
            consoleReply(QJsonValue::Null, failure("Command is too large"));
            continue;
        }
        const auto document = QJsonDocument::fromJson(line);
        if (!document.isObject()) {
            consoleReply(QJsonValue::Null, failure("Command must be a JSON object"));
            continue;
        }
        const auto request = document.object();
        consoleReply(request.value("id"), dispatch(request));
    }
    if (m_consoleBuffer.size() > maxBody) {
        m_consoleBuffer.clear();
        consoleReply(QJsonValue::Null, failure("Command is too large"));
    }
#endif
}

void SimulatorServer::consoleReply(const QJsonValue &id, const QJsonObject &result)
{
    QJsonObject response{{"id", id.isUndefined() ? QJsonValue(QJsonValue::Null) : id}};
    if (result.contains("error")) {
        response.insert("error", result.value("error"));
    } else {
        response.insert("result", result);
    }
    const auto bytes = QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    std::fflush(stdout);
}

void SimulatorServer::handleRequest(const QHttpServerRequest &request,
                                    QHttpServerResponder &responder)
{
    const QString path = request.url().path();
    const auto method = request.method();
    const auto body = request.body();
    if (body.size() > maxBody) {
        respondJson(responder, 413, failure("Request is too large"));
        return;
    }
    if (method == QHttpServerRequest::Method::Get && path == "/health") {
        respondJson(responder, 200, {{"ok", true}, {"app", "oxygen"}});
    } else if (method == QHttpServerRequest::Method::Get && path == "/state") {
        respondJson(responder, 200, state());
    } else if (method == QHttpServerRequest::Method::Get && path == "/screenshot") {
        QString error;
        const auto png = screenshot(error);
        if (png.isEmpty()) {
            respondJson(responder, 500, failure(error));
        } else {
            respond(responder, 200, "image/png", png);
        }
    } else if (method == QHttpServerRequest::Method::Post && path == "/action") {
        const auto contentType =
            request.value("content-type").split(';').first().trimmed().toLower();
        if (contentType != "application/json") {
            respondJson(responder, 415, failure("Use Content-Type: application/json"));
            return;
        }
        const auto document = QJsonDocument::fromJson(body);
        if (!document.isObject()) {
            respondJson(responder, 400, failure("Body must be a JSON object"));
            return;
        }
        const auto command = document.object();
        auto result = dispatch(command);
        result.insert("id", command.value("id"));
        respondJson(responder, result.contains("error") ? 400 : 200, result);
    } else {
        respondJson(responder, 404, failure("Use GET /state, GET /screenshot, or POST /action"));
    }
}

QJsonObject SimulatorServer::resizeWindow(const QJsonObject &request)
{
    if (!m_window) {
        return failure("The window is unavailable");
    }
    const int width = request.value("width").toInt();
    const int height = request.value("height").toInt();
    if (width < m_window->minimumWidth() || height < m_window->minimumHeight() || width > 3840 ||
        height > 2160) {
        return failure("Requested size is outside the supported window dimensions");
    }
    m_window->resize(width, height);
    return state();
}

QJsonObject SimulatorServer::sendKey(const QJsonObject &request)
{
    if (!m_window) {
        return failure("The window is unavailable");
    }
    static const QHash<QString, int> keys{{"Tab", Qt::Key_Tab},
                                          {"Backtab", Qt::Key_Backtab},
                                          {"Enter", Qt::Key_Return},
                                          {"Space", Qt::Key_Space},
                                          {"Escape", Qt::Key_Escape},
                                          {"Up", Qt::Key_Up},
                                          {"Down", Qt::Key_Down},
                                          {"Left", Qt::Key_Left},
                                          {"Right", Qt::Key_Right},
                                          {"PageUp", Qt::Key_PageUp},
                                          {"PageDown", Qt::Key_PageDown},
                                          {"Home", Qt::Key_Home},
                                          {"End", Qt::Key_End}};
    const QString name = request.value("name").toString();
    const auto key = keys.constFind(name);
    if (key == keys.cend()) {
        return failure("Unknown navigation key");
    }
    const auto modifiers = name == "Backtab" ? Qt::ShiftModifier : Qt::NoModifier;
    QKeyEvent press(QEvent::KeyPress, *key, modifiers);
    QKeyEvent release(QEvent::KeyRelease, *key, modifiers);
    QCoreApplication::sendEvent(m_window, &press);
    QCoreApplication::sendEvent(m_window, &release);
    return state();
}

QJsonObject SimulatorServer::tapWindow(const QJsonObject &request)
{
    if (!m_window) {
        return failure("The window is unavailable");
    }
    if (!request.value("x").isDouble() || !request.value("y").isDouble()) {
        return failure("tap requires numeric x and y coordinates");
    }
    const double x = request.value("x").toDouble();
    const double y = request.value("y").toDouble();
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= m_window->width() ||
        y >= m_window->height()) {
        return failure("Tap coordinates are outside the window");
    }
    const QPointF point(x, y);
    const QPointF global = m_window->mapToGlobal(point);
    QMouseEvent press(
        QEvent::MouseButtonPress, point, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(
        QEvent::MouseButtonRelease, point, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(m_window, &press);
    QCoreApplication::sendEvent(m_window, &release);
    return state();
}

QByteArray SimulatorServer::screenshot(QString &error) const
{
    if (!m_window) {
        error = "The window is unavailable";
        return {};
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    // Console commands can change the page and capture within one event-loop turn.
    polishItems(m_window->contentItem());
    if (!m_window->grabWindow().save(&buffer, "PNG")) {
        error = "Could not render the window";
        return {};
    }
    return bytes;
}

QString SimulatorServer::saveScreenshot(const QString &path) const
{
    if (path.isEmpty()) {
        return "A screenshot path is required";
    }
    QString error;
    const QByteArray bytes = screenshot(error);
    if (bytes.isEmpty()) {
        return error;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return file.errorString();
    }
    return {};
}

void SimulatorServer::respondJson(QHttpServerResponder &responder,
                                  int status,
                                  const QJsonObject &body)
{
    respond(responder,
            status,
            "application/json; charset=utf-8",
            QJsonDocument(body).toJson(QJsonDocument::Compact) + '\n');
}

void SimulatorServer::respond(QHttpServerResponder &responder,
                              int status,
                              const QByteArray &type,
                              const QByteArray &body)
{
    QHttpHeaders headers;
    headers.append("Content-Type", type);
    headers.append("Cache-Control", "no-store");
    headers.append("X-Content-Type-Options", "nosniff");
    responder.write(body, headers, static_cast<QHttpServerResponder::StatusCode>(status));
}
