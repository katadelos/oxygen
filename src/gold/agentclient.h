#ifndef OXYGEN_AGENTCLIENT_H
#define OXYGEN_AGENTCLIENT_H

#include "agentstatus.h"
#include "devices/sshconnection.h"

#include <QCoreApplication>

#include <functional>
#include <memory>

namespace GoldCommand
{
inline constexpr char SdkRunner[] = "/mnt/us/.eink-sdk/control/run";
inline constexpr char SdkPackage[] = "/mnt/us/.eink-sdk/control/package";
inline constexpr char PackageStatus[] = "/mnt/us/.eink-sdk/opkg/status";
inline constexpr char InstallFeed[] = "install-feed";
inline constexpr char SetupStatus[] = "setup-status";
inline constexpr char FinishSetup[] = "setup-finish";
inline constexpr char BeginApps[] = "begin-apps";
inline constexpr char EndApps[] = "end-apps";
inline constexpr char Disconnect[] = "management-disconnect";
inline constexpr int ReaderNeedsArchive = 3;
} // namespace GoldCommand

class QTemporaryDir;

struct PreparedApps {
    static bool readerOnly(const QStringList &apps, const QStringList &sdkPackages);
    QStringList availablePackages;
    QString sdkDirectory;
    QString readerArchive;
    QString readerVersion;
    QString readerDigest;
    qint64 readerUnpacked = 0;
};

struct AgentServices {
    QString dataRoot;
    std::function<quint16()> listen;
    std::function<void(const QString &url, const QString &path, qint64 limit)> fetchBundleFile;
    std::function<PreparedApps(const QStringList &apps,
                               const QString &platform,
                               const QString &upstream,
                               const QString &directory,
                               const QStringList &sdkPackages)>
        prepareApps;
    std::function<void(const QString &session)> servePackages;
    std::function<void()> stopServing;
    std::function<void()> pairingsChanged;
};

// Owned and called by the device worker. Each command completes synchronously;
// Command progress and state changes publish snapshots without starting another job.
class AgentClient
{
    Q_DECLARE_TR_FUNCTIONS(AgentClient)
  public:
    using Changed = std::function<void(const AgentStatus &, const DownloadStatus &)>;
    AgentClient(std::unique_ptr<AgentTransport> transport, AgentServices services, Changed changed);
    ~AgentClient();
    void setCancellation(std::shared_ptr<std::atomic_bool> cancelled);
    DownloadStatus downloads() const;
    void prepareBundle(const SetupRequest &request);
    void connectPrepared();
    void connectPaired();
    void requireManagement(const QString &session);
    void installApps(const QStringList &apps);
    void removeApp(const QString &app);
    void finishSetup();
    void disconnect();
    void storageReturned();
    void identify(const QString &deviceIdentity, const QString &session = {});
    QList<PairedDevice> pairedDevices() const;
    void forgetDevice(const QString &id);
    void cancel();
    void reset();
    void poll();

    bool transportAvailable() const { return m_transport->available(); }
    AgentTransport &pairedTransport(const QString &peer);
    AgentStatus state() const;

    const StagedPayload &payload() const { return m_payload; }

  private:
    void publish(const QString &summary = {});
    void check() const;
    [[noreturn]] void fail(const QString &message);
    [[noreturn]] void reportError(const QString &message);
    void closeTransport();
    PreparedApps prepareDownloads(const QStringList &apps, const QStringList &sdkPackages = {});
    bool requestedAppsInstalled() const;
    void preparePairingDirectory();
    void prepareBrowserDialog(const QString &unlock);
    void preparePairingKey();
    void connectAgent();
    bool reconnectToHostKey(const QStringList &directories, const QByteArray &key);
    QJsonObject command(const QString &operation, bool acknowledge = false);
    void readStatus();
    void installReader(const PreparedApps &downloads);
    AgentTransport::Result runReaderScript(const QString &action,
                                           const QStringList &arguments = {});
    void savePairing();
    bool loadPairing(const QString &directory, bool allowUntrusted = false);
    QStringList pairingDirectories() const;
    void readInstalledApps();
    AgentTransport::Result runSdk(const QStringList &arguments,
                                  const QByteArray &input = {},
                                  const QString &inputFile = {});
    AgentTransport::Endpoint sshEndpoint() const;
    void readInstalledSystem();
    void changeApps(const std::function<void()> &action);
    void installPackages(const QStringList &packages);
    void write(const QString &name, const QByteArray &data);
    QString path(const QString &name) const;
    std::unique_ptr<AgentTransport> m_transport;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    quint16 m_httpPort = 0;
    AgentServices m_services;
    Changed m_changed;
    DownloadStatus m_downloadStatus;
    AgentStatus m_status;
    QString m_directory, m_upstream;
    std::unique_ptr<QTemporaryDir> m_bundleDirectory;
    StagedPayload m_payload;
    bool m_trusted = false;
};

#endif
