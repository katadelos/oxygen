#ifndef OXYGEN_SSHCONNECTION_H
#define OXYGEN_SSHCONNECTION_H

#include <QByteArray>
#include <QJsonObject>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

class ShellChannel;

namespace KindleSsh
{
inline constexpr char Host[] = "192.168.15.244";
inline constexpr int UsbPrefixLength = 24;
inline constexpr quint16 Port = 22;
inline constexpr char User[] = "root";
inline constexpr char HostKeyType[] = "ssh-ed25519";
} // namespace KindleSsh

// Worker-thread primitives. Production and fixture transports run the same
// AgentClient commands and protocol validation.
class AgentTransport
{
  public:
    static constexpr int commandTimeoutMs = 10 * 60 * 1000;

    struct Endpoint {
        QString host;
        quint16 port = KindleSsh::Port;
        QString user = QLatin1StringView(KindleSsh::User);
        QString identityFile;
        QString knownHostsFile;
    };

    struct Result {
        int exitCode = 0;
        QByteArray output;
        QByteArray error;
    };

    using Event = std::function<void(const QJsonObject &)>;
    virtual ~AgentTransport() = default;
    virtual void setCancellation(std::shared_ptr<std::atomic_bool> cancelled) = 0;
    virtual void generateKey(const QString &privatePath) = 0;
    virtual QByteArray scanHost(const QString &host) = 0;
    virtual void connect(const Endpoint &endpoint, quint16 httpPort) = 0;
    virtual Result run(const QStringList &arguments,
                       const QByteArray &input = {},
                       const QString &inputFile = {},
                       int timeout = commandTimeoutMs,
                       const Event &event = {},
                       bool acknowledge = false) = 0;
    virtual void disconnect() = 0;
    virtual bool connected() const = 0;
    virtual bool available() const = 0;
    virtual bool poll() = 0;

    virtual bool openShell(const std::shared_ptr<ShellChannel> &) { return false; }
};

// One authenticated SSH session and loopback tunnel; one channel per command.
// Every blocking operation pumps forwarding and observes the cancellation token.
class SshConnection final : public AgentTransport
{
  public:
    explicit SshConnection(std::shared_ptr<std::atomic_bool> cancelled);
    ~SshConnection() override;
    void setCancellation(std::shared_ptr<std::atomic_bool> cancelled) override;
    void generateKey(const QString &privatePath) override;
    QByteArray scanHost(const QString &host) override;
    void connect(const Endpoint &endpoint, quint16 httpPort) override;
    Result run(const QStringList &arguments,
               const QByteArray &input = {},
               const QString &inputFile = {},
               int timeout = commandTimeoutMs,
               const Event &event = {},
               bool acknowledge = false) override;
    void disconnect() override;
    bool connected() const override;
    bool available() const override;
    bool poll() override;
    bool openShell(const std::shared_ptr<ShellChannel> &channel) override;

  private:
    struct Private;
    std::unique_ptr<Private> m_private;
};

#endif
