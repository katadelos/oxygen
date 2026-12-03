#ifndef OXYGEN_DEVICEJOBS_H
#define OXYGEN_DEVICEJOBS_H

#include "devices/devicesession.h"
#include "operationstatus.h"
#include "terminal/shellsession.h"

#include <QObject>

#include <functional>
#include <memory>

class AgentClient;
class AppCatalog;

struct DeviceFixture {
    AgentStatus agent;
    DownloadStatus downloads;
    FillerStatus filler;
    StorageProgress progress;
    QString commandError;
    bool connected = true;
};

// Executes complete operations on one device worker. UI state is a published copy;
// storage, command sequencing and cancellation stay with the running job.
class DeviceJobs final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(AgentStatus agent READ agentStatus NOTIFY agentChanged)
    Q_PROPERTY(DownloadStatus downloads READ downloads NOTIFY changed)
    Q_PROPERTY(FillerStatus filler READ fillerStatus NOTIFY changed)
    Q_PROPERTY(StorageProgress progress READ progress NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(ShellSession *shell READ shell CONSTANT)
    Q_PROPERTY(QVariantList pairedDevices READ pairedDevices NOTIFY pairedDevicesChanged)
  public:
    using Completion = std::function<void(const StorageOutcome &)>;
    using AgentAction = std::function<void(AgentClient &)>;

    bool busy() const;

    ShellSession *shell() { return &m_shell; }

    Q_INVOKABLE void readWifi(const QString &peer, bool scan);
    Q_INVOKABLE void addWifi(const QString &peer,
                             const QString &ssid,
                             const QString &security,
                             const QString &password);
    Q_INVOKABLE QString wifiValidationError(const QString &ssid,
                                            const QString &security,
                                            const QString &password) const;
    QString writingDevice() const;
    DeviceJobs(bool physical,
               DeviceSession &devices,
               const AppCatalog &catalog,
               QObject *parent = nullptr);
    ~DeviceJobs() override;
    void runStep(const OperationStep &step,
                 const SetupRequest &setup,
                 const DeviceInfo &device,
                 bool reserveStorage,
                 bool nativeSetup,
                 Completion done);
    void runAgent(AgentAction action, Completion done);
    bool filler(FillerStatus::Action action, const DeviceInfo &device);
    void cancel();
    void reset();
    void identify(const QString &identity, const QString &session);
    void setFixture(const DeviceFixture &fixture);
    void setConnected(bool connected);
    void checkAgentAvailability();
    bool simulated() const;
    AgentStatus agentStatus() const;
    const QVariantList &pairedDevices() const;
    void refreshPairedDevices();
    DownloadStatus downloads() const;
    StorageProgress progress() const;
    FillerStatus fillerStatus() const;
  signals:
    void changed();
    void agentChanged();
    void agentAvailable();
    void pairedDevicesChanged();
    void busyChanged();
    void wifiRead(const QString &peer, const QVariantMap &networks, const QString &error);
    void wifiAdded(const QString &peer,
                   const QString &ssid,
                   const QVariantMap &networks,
                   const QString &error);

  private:
    struct Private;
    ShellSession m_shell;
    std::unique_ptr<Private> m_private;
};
#endif
