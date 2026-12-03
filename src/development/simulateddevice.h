#ifndef OXYGEN_SIMULATEDDEVICE_H
#define OXYGEN_SIMULATEDDEVICE_H

#include "devices/sshconnection.h"
#include "operations/devicejobs.h"

#include <QTemporaryDir>

struct PreparedApps;

class SimulatedDevice final : public AgentTransport
{
  public:
    explicit SimulatedDevice(const QString &dataRoot);
    ~SimulatedDevice() override;
    StorageAccess &storage();
    QString storageRoot() const;
    void setFixture(const DeviceFixture &fixture);
    PreparedApps prepareApps(const QStringList &apps,
                             const QString &platform,
                             const QString &directory,
                             const QStringList &sdkPackages,
                             const QStringList &indexPackages) const;
    void setSetup(const SetupRequest &setup);
    bool available() const override;
    void setConnected(bool connected);
    QVariantMap wifiNetworks(const QString &peer) const;
    void addWifiNetwork(const QString &peer, const QString &ssid, const QString &security);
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
    bool poll() override;

  private:
    void check() const;
    QJsonObject status() const;
    QStringList installedPackages() const;
    QByteArray packageStatus() const;
    Result runReader(const QString &action);
    Result runSdk(const QStringList &args, const Event &event);
    void savePairing();

    class Storage;
    QTemporaryDir m_userstore;
    StorageJobContext m_context;
    std::unique_ptr<Storage> m_storage;
    QString m_dataRoot;
    QByteArray m_hostKey;
    AgentStatus m_agent;
    QHash<QString, QStringList> m_dependencies;
    QString m_commandError;
    QHash<QString, QVariantList> m_wifiProfiles;
    bool m_available = true;
    bool m_connected = false;
};
#endif
