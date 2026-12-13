#ifndef OXYGEN_SSHSHELL_H
#define OXYGEN_SSHSHELL_H

#include "shellchannel.h"

#include <QCoreApplication>
#include <QElapsedTimer>

#include <libssh/libssh.h>
#include <memory>

class SshShell
{
    Q_DECLARE_TR_FUNCTIONS(SshShell)
  public:
    SshShell(ssh_session session, std::shared_ptr<ShellChannel> pipe);
    ~SshShell();
    bool pump();

  private:
    enum Phase {
        OpenChannel,
        RequestPty,
        RequestShell,
        Running
    };

    bool finish(QString error = {});
    bool start();
    bool io();
    bool writeInput();

    ssh_session m_session;
    std::unique_ptr<ssh_channel_struct, decltype(&ssh_channel_free)> m_channel;
    std::shared_ptr<ShellChannel> m_pipe;
    Phase m_phase = OpenChannel;
    QElapsedTimer m_deadline;
    QSize m_size;
    QByteArray m_pending;
    qsizetype m_sent = 0;
};
#endif
