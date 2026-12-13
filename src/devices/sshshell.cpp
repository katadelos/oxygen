#include "sshshell.h"

#include <algorithm>

namespace
{
constexpr int blockSize = 16 * 1024;
}

SshShell::SshShell(ssh_session session, std::shared_ptr<ShellChannel> pipe)
    : m_session(session), m_channel(ssh_channel_new(session), ssh_channel_free),
      m_pipe(std::move(pipe)), m_size(m_pipe->size())
{
    m_deadline.start();
}

SshShell::~SshShell()
{
    if (m_pipe)
        finish(ssh_is_connected(m_session) ? QString{}
                                           : tr("The Kindle shell connection was interrupted."));
}

bool SshShell::finish(QString error)
{
    m_channel.reset();
    auto pipe = std::move(m_pipe);
    pipe->stopped = true;
    pipe->ended(std::move(error));
    return false;
}

bool SshShell::start()
{
    if (!m_channel || m_deadline.hasExpired(10000))
        return finish(tr("Could not open the Kindle shell."));
    while (m_phase != Running) {
        int result;
        Phase next;
        switch (m_phase) {
        case OpenChannel:
            next = RequestPty;
            result = ssh_channel_open_session(m_channel.get());
            break;
        case RequestPty:
            next = RequestShell;
            result = ssh_channel_request_pty_size(
                m_channel.get(), "xterm-256color", m_size.width(), m_size.height());
            break;
        case RequestShell:
            next = Running;
            result = ssh_channel_request_shell(m_channel.get());
            break;
        default:
            return false;
        }
        if (result == SSH_AGAIN)
            return true;
        if (result != SSH_OK)
            return finish(tr("Could not open the Kindle shell.") + " " +
                          QString::fromUtf8(ssh_get_error(m_session)));
        m_phase = next;
    }
    m_pipe->opened();
    return true;
}

bool SshShell::io()
{
    // Drain the remote PTY before observing EOF; a final prompt or command
    // response can arrive in the same packet as the close.
    char buffer[blockSize];
    for (int stream = 0; stream < 2; ++stream) {
        for (int i = 0; i < 4; ++i) {
            const auto space = std::min<qsizetype>(sizeof(buffer), m_pipe->readCapacity());
            if (!space)
                return true;
            const int n = ssh_channel_read_nonblocking(m_channel.get(), buffer, space, stream);
            if (n == SSH_AGAIN || n == SSH_EOF || n == 0)
                break;
            if (n < 0)
                return finish(tr("The Kindle shell connection was interrupted."));
            m_pipe->receive(buffer, n);
        }
    }
    if (ssh_channel_is_eof(m_channel.get()) || ssh_channel_is_closed(m_channel.get())) {
        if (ssh_channel_poll(m_channel.get(), 0) > 0 || ssh_channel_poll(m_channel.get(), 1) > 0)
            return true;
        return finish();
    }

    const auto size = m_pipe->size();
    if (size != m_size) {
        const int result =
            ssh_channel_change_pty_size(m_channel.get(), size.width(), size.height());
        if (result == SSH_OK)
            m_size = size;
        else if (result != SSH_AGAIN)
            return finish(tr("Could not resize the Kindle shell."));
    }
    return writeInput();
}

bool SshShell::writeInput()
{
    if (m_sent == m_pending.size()) {
        m_pending = m_pipe->takeInput();
        m_sent = 0;
    }
    if (m_pending.isEmpty())
        return true;
    const auto count = std::min<qsizetype>(blockSize, m_pending.size() - m_sent);
    const int n = ssh_channel_write(m_channel.get(), m_pending.constData() + m_sent, count);
    if (n < 0 && n != SSH_AGAIN)
        return finish(tr("The Kindle shell connection was interrupted."));
    if (n > 0)
        m_sent += n;
    return true;
}

bool SshShell::pump()
{
    if (m_pipe->stopped)
        return finish();
    return m_phase == Running ? io() : start();
}
