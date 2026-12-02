#ifndef OXYGEN_SHELLCHANNEL_H
#define OXYGEN_SHELLCHANNEL_H

#include <QByteArray>
#include <QMutex>
#include <QSize>
#include <QString>

#include <atomic>
#include <functional>
#include <utility>

// One PTY. The UI and the SSH worker exchange bytes without calling libssh
// from different threads, even while a management command is running.
class ShellChannel
{
  public:
    explicit ShellChannel(QSize initialSize) : m_size(initialSize) {}

    std::function<void()> opened, readable;
    std::function<void(QString)> ended;
    std::atomic_bool stopped{false};
    static constexpr qsizetype limit = 1024 * 1024;

    QSize size() const
    {
        QMutexLocker lock(&m_mutex);
        return m_size;
    }

    void resize(QSize size)
    {
        QMutexLocker lock(&m_mutex);
        m_size = size;
    }

    bool send(const QByteArray &bytes)
    {
        QMutexLocker lock(&m_mutex);
        if (stopped || bytes.size() > limit - m_input.size())
            return false;
        m_input.append(bytes);
        return true;
    }

    QByteArray takeInput()
    {
        QMutexLocker lock(&m_mutex);
        return std::exchange(m_input, {});
    }

    qsizetype readCapacity() const
    {
        QMutexLocker lock(&m_mutex);
        return limit - m_output.size();
    }

    void receive(const char *bytes, qsizetype size)
    {
        bool notify;
        {
            QMutexLocker lock(&m_mutex);
            notify = m_output.isEmpty();
            m_output.append(bytes, size);
        }
        if (notify)
            readable();
    }

    QByteArray takeOutput()
    {
        QMutexLocker lock(&m_mutex);
        return std::exchange(m_output, {});
    }

  private:
    mutable QMutex m_mutex;
    QSize m_size;
    QByteArray m_input, m_output;
};

#endif
