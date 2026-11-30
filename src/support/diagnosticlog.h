#ifndef OXYGEN_DIAGNOSTICLOG_H
#define OXYGEN_DIAGNOSTICLOG_H

#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QThread>

// A bounded, thread-safe diagnostic history shared by native operations and Qt.
class DiagnosticLog : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY changed)
  public:
    static DiagnosticLog &instance();
    void initialize(bool persistent);
    void record(const QString &level, const QString &component, const QString &message);
    QString text() const;
    Q_INVOKABLE void copyToClipboard() const;
  signals:
    void changed();

  private:
    DiagnosticLog() = default;
    mutable QMutex m_mutex;
    QStringList m_lines;
    QString m_path;
    QThread m_writerThread;
    QObject *m_writer = nullptr;
    QByteArray m_pendingBytes;
    bool m_writeQueued = false;
    void stopWriter();
    void flush();
};

#endif // OXYGEN_DIAGNOSTICLOG_H
