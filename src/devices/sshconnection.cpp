#include "sshconnection.h"

#include "sshshell.h"
#include "storage/storageaccess.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QSaveFile>
#include <QTcpSocket>
#include <QThread>
#include <QUdpSocket>

#include <algorithm>
#include <chrono>
#include <libssh/libssh.h>
#include <utility>
#include <vector>
#ifdef Q_OS_WIN
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif
namespace
{
constexpr int pollMilliseconds = 25;
constexpr long operationTimeoutSeconds = 10;
constexpr int operationTimeoutMs = operationTimeoutSeconds * 1000;
constexpr qsizetype errorTailBytes = 8 * 1024;
constexpr qsizetype maxResponseBytes = 1024 * 1024;
constexpr qsizetype blockSize = 64LL * 1024;

struct Control {
    std::shared_ptr<std::atomic_bool> cancelled;

    void check() const
    {
        if (cancelled && cancelled->load()) {
            throw StorageCancelled{};
        }
    }
};

QHostAddress usbSourceAddress()
{
    const QHostAddress kindle{QLatin1StringView(KindleSsh::Host)};
    QList<QHostAddress> candidates;
    for (const auto &interface : QNetworkInterface::allInterfaces()) {
        const auto flags = interface.flags();
        if (!flags.testFlags(QNetworkInterface::IsUp | QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack) ||
            interface.type() == QNetworkInterface::Wifi) {
            continue;
        }
        const bool foundOtherAdapter = !candidates.isEmpty();
        for (const auto &entry : interface.addressEntries()) {
            const auto ip = entry.ip();
            if (ip != kindle && ip.isInSubnet(kindle, KindleSsh::UsbPrefixLength)) {
                if (foundOtherAdapter) {
                    return {};
                }
                candidates.append(ip);
            }
        }
    }
    if (candidates.isEmpty()) {
        return {};
    }
    // The address and the route can appear separately during USB enumeration.
    // A UDP connect reports the route's source address without sending a packet.
    QUdpSocket route;
    route.setProxy(QNetworkProxy::NoProxy);
    route.connectToHost(kindle, KindleSsh::Port);
    const auto source = route.localAddress();
    return candidates.contains(source) ? source : QHostAddress{};
}

QHostAddress waitForUsbAddress(const Control &control)
{
    QElapsedTimer timer;
    timer.start();
    for (;;) {
        control.check();
        const auto source = usbSourceAddress();
        if (!source.isNull()) {
            return source;
        }
        if (timer.durationElapsed() >= std::chrono::minutes(3)) {
            throw StorageFailure{"Timed out waiting for a USB network route to the Kindle. "
                                 "Check the USB connection and try again."};
        }
        QThread::msleep(100);
    }
}

using Key = std::unique_ptr<ssh_key_struct, decltype(&ssh_key_free)>;
using Channel = std::unique_ptr<ssh_channel_struct, decltype(&ssh_channel_free)>;
using SshEvent = std::unique_ptr<ssh_event_struct, decltype(&ssh_event_free)>;
using SshText = std::unique_ptr<char, decltype(&ssh_string_free_char)>;

void require(bool condition, const QString &message)
{
    if (!condition) {
        throw StorageFailure{message};
    }
}

QString sshError(ssh_session session, const QString &operation)
{
    return operation + ": " + QString::fromUtf8(ssh_get_error(session));
}

class SessionEvents
{
  public:
    explicit SessionEvents(ssh_session session)
        : m_session(session), m_event(ssh_event_new(), ssh_event_free)
    {
        require(m_event && ssh_event_add_session(m_event.get(), m_session) == SSH_OK,
                "Could not poll the SSH handshake");
    }

    ~SessionEvents() { ssh_event_remove_session(m_event.get(), m_session); }

    int poll() { return ssh_event_dopoll(m_event.get(), pollMilliseconds); }

  private:
    ssh_session m_session;
    SshEvent m_event;
};

int runSetup(ssh_session session,
             const Control &control,
             const QString &timeoutMessage,
             const std::function<int()> &operation)
{
    control.check();
    int result = operation();
    if (result != SSH_AGAIN) {
        return result;
    }
    SessionEvents events(session);
    QElapsedTimer deadline;
    deadline.start();
    while (result == SSH_AGAIN) {
        control.check();
        require(deadline.elapsed() < operationTimeoutMs, timeoutMessage);
        const int polled = events.poll();
        result = operation();
        require(polled != SSH_ERROR || result != SSH_AGAIN,
                sshError(session, "The Kindle SSH handshake failed"));
    }
    control.check();
    return result;
}

class Session
{
  public:
    Session(const AgentTransport::Endpoint &endpoint, const Control &control)
    {
        m_session.reset(ssh_new());
        require(bool(m_session), "Could not allocate an SSH session");
        const bool noConfig = false;
        const unsigned int port = endpoint.port;
        option(SSH_OPTIONS_PROCESS_CONFIG, &noConfig);
        option(SSH_OPTIONS_HOST, endpoint.host.toUtf8().constData());
        option(SSH_OPTIONS_PORT, &port);
        // A socket opened during USB enumeration can stay on the default route.
        m_sourceAddress = waitForUsbAddress(control);
        option(SSH_OPTIONS_BINDADDR, m_sourceAddress.toString().toLatin1().constData());
        option(SSH_OPTIONS_USER, endpoint.user.toUtf8().constData());
        option(SSH_OPTIONS_TIMEOUT, &operationTimeoutSeconds);
        option(SSH_OPTIONS_HOSTKEYS, KindleSsh::HostKeyType);
        // Neither system known-hosts nor agent/config identities participate in pairing.
        option(SSH_OPTIONS_GLOBAL_KNOWNHOSTS, "/dev/null");
        option(SSH_OPTIONS_IDENTITY_AGENT, "none");
        if (!endpoint.knownHostsFile.isEmpty()) {
            option(SSH_OPTIONS_KNOWNHOSTS, QFile::encodeName(endpoint.knownHostsFile).constData());
        }
        ssh_set_blocking(get(), 0);
        const int result = runSetup(get(),
                                    control,
                                    "The Kindle SSH connection over USB timed out",
                                    [this] { return ssh_connect(get()); });
        require(result == SSH_OK, sshError(get(), "Could not connect to the Kindle"));
    }

    ~Session()
    {
        if (m_session) {
            ssh_disconnect(get());
        }
    }

    ssh_session get() const { return m_session.get(); }

    bool hasUsbRoute()
    {
        // An idle TCP socket can stay established after its USB interface disappears.
        if (m_nextRouteCheck.hasExpired()) {
            if (usbSourceAddress() != m_sourceAddress) {
                return false;
            }
            m_nextRouteCheck.setRemainingTime(std::chrono::seconds(1));
        }
        return true;
    }

    void authenticate(const AgentTransport::Endpoint &endpoint, const Control &control)
    {
        require(!endpoint.knownHostsFile.isEmpty() &&
                    ssh_session_is_known_server(get()) == SSH_KNOWN_HOSTS_OK,
                "The Kindle SSH identity does not match the saved pairing");
        ssh_key raw = nullptr;
        const int imported = ssh_pki_import_privkey_file(
            QFile::encodeName(endpoint.identityFile).constData(), nullptr, nullptr, nullptr, &raw);
        const Key key(raw, ssh_key_free);
        require(imported == SSH_OK, "The pairing private key could not be read");
        const auto authenticate = [this, &key] {
            const int result = ssh_userauth_publickey(get(), nullptr, key.get());
            return result == SSH_AUTH_AGAIN ? SSH_AGAIN : result;
        };
        const int authenticated =
            runSetup(get(), control, "Authenticating the Kindle pairing key timed out", authenticate);
        require(authenticated == SSH_AUTH_SUCCESS,
                sshError(get(), "The Kindle rejected the pairing key"));
    }

  private:
    std::unique_ptr<ssh_session_struct, decltype(&ssh_free)> m_session{nullptr, ssh_free};
    QHostAddress m_sourceAddress;
    QDeadlineTimer m_nextRouteCheck;

    void option(ssh_options_e name, const void *value)
    {
        const int result = ssh_options_set(get(), name, value);
        require(result == SSH_OK, sshError(get(), "Could not configure SSH"));
    }
};

QByteArray publicKey(ssh_key key)
{
    char *raw = nullptr;
    const int exported = ssh_pki_export_pubkey_base64(key, &raw);
    const SshText text(raw, ssh_string_free_char);
    require(exported == SSH_OK && text, "Could not export the SSH public key");
    return QByteArray(KindleSsh::HostKeyType) + ' ' + text.get();
}

void saveKeyFile(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly), "Could not create the pairing key file");
    require(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner),
            "Could not protect the pairing key file");
    require(file.write(bytes) == bytes.size() && file.commit(), "Could not save the pairing key");
}

void generateKey(const QString &path, const Control &control)
{
    control.check();
    ssh_key raw = nullptr;
    const int generated = ssh_pki_generate_key(SSH_KEYTYPE_ED25519, nullptr, &raw);
    const Key key(raw, ssh_key_free);
    require(generated == SSH_OK, "Could not generate an Ed25519 pairing key");
    char *encoded = nullptr;
    const int exported = ssh_pki_export_privkey_base64_format(
        key.get(), nullptr, nullptr, nullptr, &encoded, SSH_FILE_FORMAT_OPENSSH);
    const SshText secret(encoded, ssh_string_free_char);
    require(exported == SSH_OK && secret, "Could not export the pairing private key");
    control.check();
    saveKeyFile(path, QByteArray(secret.get()));
    saveKeyFile(path + ".pub", publicKey(key.get()) + '\n');
}

QByteArray scanHost(const AgentTransport::Endpoint &endpoint, const Control &control)
{
    control.check();
    const Session session(endpoint, control);
    control.check();
    ssh_key raw = nullptr;
    const int found = ssh_get_server_publickey(session.get(), &raw);
    const Key key(raw, ssh_key_free);
    require(found == SSH_OK && key && ssh_key_type(key.get()) == SSH_KEYTYPE_ED25519,
            "The Kindle did not provide an Ed25519 host key");
    const QString name = endpoint.port == KindleSsh::Port
                             ? endpoint.host
                             : QString("[%1]:%2").arg(endpoint.host).arg(endpoint.port);
    return name.toUtf8() + ' ' + publicKey(key.get()) + '\n';
}

// Only bounded byte transport lives here. Qt owns the TCP socket and libssh
// owns channel framing/window management; neither may close the other's fd.
class ForwardedConnection
{
  public:
    ForwardedConnection(ssh_session session, Channel channel, quint16 port)
        : m_session(session), m_channel(std::move(channel))
    {
        m_socket.setReadBufferSize(blockSize);
        m_socket.connectToHost(QHostAddress::LocalHost, port);
        require(m_socket.waitForConnected(1000), "Could not connect the package tunnel locally");
    }

    bool closed() const { return ssh_channel_is_closed(m_channel.get()); }

    void pump()
    {
        if (closed()) {
            return;
        }
        receiveRemote();
        if (m_socket.bytesToWrite()) {
            m_socket.waitForBytesWritten(0);
        }
        sendLocal();
        finishDirections();
    }

  private:
    ssh_session m_session;
    Channel m_channel;
    QTcpSocket m_socket;
    QByteArray m_pending;
    bool m_inputFinished = false;
    bool m_outputFinished = false;

    void receiveRemote()
    {
        if (m_socket.bytesToWrite() >= blockSize || m_outputFinished) {
            return;
        }
        char bytes[blockSize];
        const int count = ssh_channel_read_nonblocking(m_channel.get(), bytes, sizeof(bytes), 0);
        if (count == SSH_AGAIN || count == SSH_EOF || count == 0) {
            return;
        }
        require(count > 0, sshError(m_session, "Could not read the package tunnel"));
        require(m_socket.write(bytes, count) == count,
                "Could not write to the local package server");
    }

    void sendLocal()
    {
        if (m_inputFinished) {
            return;
        }
        if (m_pending.isEmpty()) {
            if (!m_socket.bytesAvailable() && m_socket.state() == QAbstractSocket::ConnectedState) {
                m_socket.waitForReadyRead(0);
            }
            if (m_socket.bytesAvailable()) {
                m_pending = m_socket.read(blockSize);
            }
        }
        if (m_pending.isEmpty()) {
            return;
        }
        const int written = ssh_channel_write(
            m_channel.get(), m_pending.constData(), static_cast<uint32_t>(m_pending.size()));
        if (written == SSH_AGAIN) {
            return;
        }
        require(written >= 0, sshError(m_session, "Could not send the package tunnel response"));
        m_pending.remove(0, written);
    }

    void finishDirections()
    {
        if (!m_inputFinished && m_pending.isEmpty() && !m_socket.bytesAvailable() &&
            m_socket.state() == QAbstractSocket::UnconnectedState) {
            const int result = ssh_channel_send_eof(m_channel.get());
            require(result == SSH_OK || result == SSH_AGAIN,
                    "Could not close the package tunnel input");
            m_inputFinished = result == SSH_OK;
        }
        if (!m_outputFinished && ssh_channel_is_eof(m_channel.get()) &&
            ssh_channel_poll(m_channel.get(), 0) <= 0 && !m_socket.bytesToWrite()) {
            if (m_socket.state() == QAbstractSocket::ConnectedState) {
#ifdef Q_OS_WIN
                ::shutdown(static_cast<SOCKET>(m_socket.socketDescriptor()), SD_SEND);
#else
                ::shutdown(static_cast<int>(m_socket.socketDescriptor()), SHUT_WR);
#endif
            }
            m_outputFinished = true;
        }
    }
};

} // namespace

struct SshConnection::Private {
    Control control;
    std::unique_ptr<Session> session;
    SshEvent event{nullptr, ssh_event_free};
    std::vector<std::unique_ptr<ForwardedConnection>> forwarded;
    std::unique_ptr<SshShell> shell;
    quint16 port = 0;

    void disconnect()
    {
        shell.reset();
        forwarded.clear();
        if (event && session) {
            ssh_event_remove_session(event.get(), session->get());
        }
        event.reset();
        session.reset();
    }

    ~Private() { disconnect(); }

    bool connected() const { return session && ssh_is_connected(session->get()); }

    bool read(ssh_channel channel, int stream, QByteArray &output, bool tail = false)
    {
        char bytes[blockSize];
        for (int i = 0; i < 16; ++i) {
            const int count = ssh_channel_read_nonblocking(channel, bytes, sizeof(bytes), stream);
            if (count == SSH_AGAIN || count == 0 || count == SSH_EOF) {
                return true;
            }
            require(count > 0, sshError(session->get(), "Could not read the Kindle command"));
            output.append(bytes, count);
            if (tail) {
                output = output.right(errorTailBytes);
            }
            require(output.size() <= maxResponseBytes,
                    "The device response exceeded its size limit");
        }
        return false;
    }

    bool pump(int timeout = pollMilliseconds)
    {
        control.check();
        if (!connected() || !session->hasUsbRoute()) {
            return false;
        }
        const int result = ssh_event_dopoll(event.get(), timeout);
        if (!ssh_is_connected(session->get())) {
            return false;
        }
        require(result != SSH_ERROR, sshError(session->get(), "SSH polling failed"));
        if (shell && !shell->pump()) {
            shell.reset();
        }
        for (auto &connection : forwarded) {
            connection->pump();
        }
        forwarded.erase(std::remove_if(forwarded.begin(),
                                       forwarded.end(),
                                       [](const auto &connection) { return connection->closed(); }),
                        forwarded.end());
        int destination = 0;
        Channel channel(
            ssh_channel_open_forward_port(session->get(), 0, &destination, nullptr, nullptr),
            ssh_channel_free);
        if (channel) {
            require(destination == port, "The Kindle requested an unexpected tunnel port");
            require(forwarded.size() < 32, "Too many package tunnel connections");
            forwarded.push_back(
                std::make_unique<ForwardedConnection>(session->get(), std::move(channel), port));
        }
        return true;
    }

    int retry(const std::function<int()> &operation)
    {
        QElapsedTimer deadline;
        deadline.start();
        int result;
        while ((result = operation()) == SSH_AGAIN) {
            require(deadline.elapsed() < operationTimeoutMs, "The Kindle SSH operation timed out");
            require(pump(), "The Kindle SSH connection closed");
        }
        control.check();
        return result;
    }

    Channel open(const QString &command)
    {
        Channel channel(ssh_channel_new(session->get()), ssh_channel_free);
        require(bool(channel), "Could not allocate the Kindle command channel");
        require(retry([&] { return ssh_channel_open_session(channel.get()); }) == SSH_OK,
                sshError(session->get(), "Could not open the Kindle command channel"));
        require(retry([&] {
                    return ssh_channel_request_exec(channel.get(), command.toUtf8().constData());
                }) == SSH_OK,
                sshError(session->get(), "Could not start the Kindle command"));
        return channel;
    }

    void send(ssh_channel channel, const QByteArray &bytes)
    {
        qsizetype offset = 0;
        QElapsedTimer deadline;
        deadline.start();
        while (offset < bytes.size()) {
            control.check();
            require(deadline.elapsed() < AgentTransport::commandTimeoutMs,
                    "The Kindle upload timed out");
            const int count =
                ssh_channel_write(channel,
                                  bytes.constData() + offset,
                                  static_cast<uint32_t>(qMin(blockSize, bytes.size() - offset)));
            require(count >= 0 || count == SSH_AGAIN, "Could not send data to the Kindle");
            if (count > 0) {
                offset += count;
            }
            require(pump(), "The Kindle SSH connection closed during transfer");
        }
    }
};

SshConnection::SshConnection(std::shared_ptr<std::atomic_bool> cancelled)
    : m_private(std::make_unique<Private>())
{
    setCancellation(std::move(cancelled));
}

SshConnection::~SshConnection() = default;

void SshConnection::setCancellation(std::shared_ptr<std::atomic_bool> cancelled)
{
    m_private->control.cancelled = std::move(cancelled);
}

void SshConnection::generateKey(const QString &path)
{
    ::generateKey(path, m_private->control);
}

QByteArray SshConnection::scanHost(const QString &host)
{
    return ::scanHost({host, 22, "root", {}, {}}, m_private->control);
}

void SshConnection::disconnect()
{
    m_private->disconnect();
}

bool SshConnection::connected() const
{
    return m_private->connected();
}

bool SshConnection::openShell(const std::shared_ptr<ShellChannel> &channel)
{
    if (!connected()) {
        return false;
    }
    m_private->shell = std::make_unique<SshShell>(m_private->session->get(), channel);
    return true;
}

bool SshConnection::poll()
{
    if (!m_private->session) {
        return false;
    }
    try {
        if (m_private->pump(m_private->shell ? 0 : pollMilliseconds)) {
            return true;
        }
    } catch (const StorageFailure &) {
        disconnect();
        return false;
    }
    disconnect();
    return false;
}

bool SshConnection::available() const
{
    return !usbSourceAddress().isNull();
}

void SshConnection::connect(const Endpoint &endpoint, quint16 httpPort)
{
    disconnect();
    auto &s = *m_private;
    s.session = std::make_unique<Session>(endpoint, s.control);
    s.session->authenticate(endpoint, s.control);
    s.event.reset(ssh_event_new());
    require(s.event && ssh_event_add_session(s.event.get(), s.session->get()) == SSH_OK,
            "Could not attach the SSH session to its event loop");
    s.port = httpPort;
    int boundPort = 0;
    require(httpPort && s.retry([&] {
        return ssh_channel_listen_forward(s.session->get(), "127.0.0.1", httpPort, &boundPort);
    }) == SSH_OK,
            "Could not open the package tunnel");
}

AgentTransport::Result SshConnection::run(const QStringList &arguments,
                                          const QByteArray &input,
                                          const QString &inputFile,
                                          int timeout,
                                          const Event &event,
                                          bool acknowledge)
{
    auto &s = *m_private;
    require(connected(), "Connect to the Kindle before running a command");
    QStringList quoted;
    for (auto argument : arguments) {
        argument.replace('\'', "'\\''");
        quoted.append('\'' + argument + '\'');
    }
    auto channel = s.open(quoted.join(' '));
    s.send(channel.get(), input);
    if (!inputFile.isEmpty()) {
        QFile file(inputFile);
        require(file.open(QIODevice::ReadOnly), "Could not open the file to upload");
        while (!file.atEnd()) {
            const auto bytes = file.read(blockSize);
            require(file.error() == QFileDevice::NoError, "Could not read the upload file");
            s.send(channel.get(), bytes);
        }
    }
    auto closeInput = [&] {
        require(s.retry([&] { return ssh_channel_send_eof(channel.get()); }) == SSH_OK,
                "Could not finish the Kindle command input");
    };
    if (!acknowledge) {
        closeInput();
    }
    QByteArray progress;
    bool acknowledged = false;
    Result result;
    QElapsedTimer deadline;
    deadline.start();
    while (true) {
        const bool outputDone = s.read(channel.get(), 0, result.output);
        QByteArray chunk;
        const bool errorDone = s.read(channel.get(), 1, chunk);
        result.error = (result.error + chunk).right(errorTailBytes);
        progress += chunk;
        require(progress.size() <= maxResponseBytes, "The device progress exceeded its size limit");
        while (progress.contains('\n')) {
            const auto end = progress.indexOf('\n');
            const auto update = QJsonDocument::fromJson(progress.left(end)).object();
            if (event && !update.isEmpty()) {
                event(update);
            }
            progress.remove(0, end + 1);
        }
        if (acknowledge && result.output.contains('\n')) {
            closeInput();
            acknowledge = false;
            acknowledged = true;
        }
        if (ssh_channel_is_closed(channel.get()) && outputDone && errorDone) {
            break;
        }
        require(deadline.elapsed() < timeout, "The Kindle command timed out");
        if (!s.pump()) {
            require(acknowledged, "The Kindle connection closed during a command");
            return result;
        }
    }
    uint32_t code = 0;
    char *signal = nullptr;
    const int status = ssh_channel_get_exit_state(channel.get(), &code, &signal, nullptr);
    const SshText signalName(signal, ssh_string_free_char);
    require(acknowledged || (status == SSH_OK && (!signalName || !signalName.get()[0])),
            "The Kindle command did not exit normally");
    result.exitCode = static_cast<int>(code);
    return result;
}
