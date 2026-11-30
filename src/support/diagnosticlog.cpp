#include "diagnosticlog.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>

#include <cstdio>

namespace
{
constexpr qint64 maximumBytes = 1024LL * 1024;
constexpr int maximumLines = 2000;

QString sanitized(QString value)
{
    value.replace(QDir::homePath(), "<home>");
    value.replace(QRegularExpression(R"(/Volumes/[^/\r\n"]+)"), "/Volumes/<device>");
    value.replace(QRegularExpression(R"(/(?:run/)?media/[^/\r\n"]+/[^/\r\n"]+)"),
                  "/media/<user>/<device>");
    value.replace(QRegularExpression("[\\r\\n]+"), " | ");
    return value.left(6000);
}

QString messageLevel(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:
        return "DEBUG";
    case QtInfoMsg:
        return "INFO";
    case QtWarningMsg:
        return "WARN";
    case QtCriticalMsg:
        return "ERROR";
    case QtFatalMsg:
        return "FATAL";
    }
    Q_UNREACHABLE();
}

QStringList readHistory(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const bool truncated = file.size() > maximumBytes;
    if (truncated) {
        file.seek(file.size() - maximumBytes);
    }
    auto lines = QString::fromUtf8(file.read(maximumBytes)).split('\n', Qt::SkipEmptyParts);
    if (truncated && !lines.isEmpty()) {
        lines.removeFirst();
    }
    return lines;
}

void qtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    DiagnosticLog::instance().record(
        messageLevel(type), QString::fromUtf8(context.category ? context.category : "Qt"), message);
    const auto bytes = message.toLocal8Bit();
    std::fprintf(stderr, "%s\n", bytes.constData());
}
} // namespace

DiagnosticLog &DiagnosticLog::instance()
{
    // The Qt message handler remains available during application teardown.
    static auto *log = new DiagnosticLog;
    return *log;
}

void DiagnosticLog::initialize(bool persistent)
{
    if (persistent) {
        const QString directory =
            QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs";
        if (QDir().mkpath(directory)) {
            m_path = directory + "/oxygen.log";
            for (const auto &path : {m_path + ".previous", m_path}) {
                m_lines.append(readHistory(path));
            }
            while (m_lines.size() > maximumLines) {
                m_lines.removeFirst();
            }
        }
    }
    if (!m_path.isEmpty()) {
        m_writer = new QObject;
        m_writer->moveToThread(&m_writerThread);
        connect(&m_writerThread, &QThread::finished, m_writer, &QObject::deleteLater);
        m_writerThread.setObjectName("oxygen-logs");
        m_writerThread.start();
        connect(QCoreApplication::instance(),
                &QCoreApplication::aboutToQuit,
                this,
                &DiagnosticLog::stopWriter);
    }
    qInstallMessageHandler(qtMessage);
    record("INFO",
           "app",
           QString("Session started · Oxygen %1 · Qt %2 · %3 · %4 · %5")
               .arg(QCoreApplication::applicationVersion(),
                    QString::fromLatin1(qVersion()),
                    QSysInfo::prettyProductName(),
                    QSysInfo::currentCpuArchitecture(),
                    persistent ? "native" : "simulator"));
}

void DiagnosticLog::stopWriter()
{
    {
        const QMutexLocker lock(&m_mutex);
        m_writer = nullptr;
    }
    m_writerThread.quit();
    m_writerThread.wait();
    flush();
}

void DiagnosticLog::record(const QString &level, const QString &component, const QString &message)
{
    const QString line = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + " [" +
                         level + "] " + component + ": " + sanitized(message);
    {
        const QMutexLocker lock(&m_mutex);
        m_lines.append(line);
        while (m_lines.size() > maximumLines) {
            m_lines.removeFirst();
        }
        if (m_writer) {
            m_pendingBytes += (line + '\n').toUtf8();
        }
        if (m_writer && !m_writeQueued) {
            m_writeQueued = true;
            QMetaObject::invokeMethod(m_writer, [this] { flush(); }, Qt::QueuedConnection);
        }
    }
    emit changed();
}

QString DiagnosticLog::text() const
{
    const QMutexLocker lock(&m_mutex);
    return m_lines.join('\n');
}

void DiagnosticLog::copyToClipboard() const
{
    QGuiApplication::clipboard()->setText(text());
}

void DiagnosticLog::flush()
{
    QByteArray bytes;
    {
        const QMutexLocker lock(&m_mutex);
        bytes.swap(m_pendingBytes);
        m_writeQueued = false;
    }
    if (bytes.isEmpty()) {
        return;
    }
    if (QFileInfo(m_path).size() + bytes.size() > maximumBytes) {
        QFile::remove(m_path + ".previous");
        QFile::rename(m_path, m_path + ".previous");
    }
    QFile file(m_path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        file.write(bytes);
    }
}
