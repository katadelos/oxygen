#ifndef OXYGEN_OPERATIONCONTROLLER_H
#define OXYGEN_OPERATIONCONTROLLER_H

#include "bootstrapplan.h"
#include "devicejobs.h"

#include <QTimer>

#include <optional>

// Sole owner of journey position, retries, cancellation and completion.
class OperationController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(OperationStatus status READ status NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool canInstallApps READ canInstallApps NOTIFY changed)
    Q_PROPERTY(bool canSelectApps READ canSelectApps NOTIFY changed)
    Q_PROPERTY(bool managementBusy READ managementBusy NOTIFY changed)
    Q_PROPERTY(bool canForgetDevice READ canForgetDevice NOTIFY changed)
    Q_PROPERTY(bool canReviewFirmware READ canReviewFirmware NOTIFY changed)
    Q_PROPERTY(QString pairingError READ pairingError NOTIFY changed)
    Q_PROPERTY(ManagementStatus management READ management NOTIFY changed)
  public:
    OperationController(Preferences &preferences,
                        DeviceSession &devices,
                        AppCatalog &catalog,
                        bool physical,
                        QObject *parent = nullptr);

    DeviceJobs &jobs() { return m_jobs; }

    SelectionModel *selection() { return &m_selection; }

    OperationStatus status() const;

    bool canStart() const;
    bool canSelectApps() const;
    bool managementBusy() const;
    void catalogsReady();
    bool canInstallApps() const;
    bool canForgetDevice() const;
    bool canReviewFirmware() const;

    QString pairingError() const { return m_pairingError; }

    ManagementStatus management() const;

    Q_INVOKABLE bool setToolSelected(const QString &id, bool selected);
    Q_INVOKABLE bool installSelectedApps();
    Q_INVOKABLE bool start();
    Q_INVOKABLE bool next();
    bool back();
    Q_INVOKABLE void reset();
    Q_INVOKABLE void retry();
    Q_INVOKABLE bool reviewFirmware();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void retryManagement();
    Q_INVOKABLE void dismissInstallation();

    Q_INVOKABLE void disconnect();
    Q_INVOKABLE void uninstallApp(const QString &app);
    Q_INVOKABLE void forgetDevice(const QString &id);
    Q_INVOKABLE bool runFiller(Filler::Action action = Filler::Action::None);
    // Fake backends may choose a starting instruction; real backends reject it.
    Q_INVOKABLE bool preview(int stage = OperationStage::Device, int index = 0);
  signals:
    void changed();

  private:
    struct ManagementRequest {
        enum Kind {
            Install,
            Remove,
            Disconnect
        };

        Kind kind;
        QString session;
        QStringList apps;
        QStringList remainingApps(const AgentStatus &agent) const;
        void run(AgentClient &client) const;
    };

    void discoverPairedDevice();
    void runManagement(ManagementRequest request);
    void finishManagement();
    void reconcileManagement(const AgentStatus &agent);
    void waitForStorage();
    void enter();
    void agentChanged();
    void deviceChanged();
    void finishStep();
    void fail(const QString &error);
    void stepFinished(const StorageOutcome &outcome);
    SetupRequest request() const;
    void resumePairedSetup();
    Preferences &m_preferences;
    DeviceSession &m_devices;
    DeviceJobs m_jobs;
    SelectionModel m_selection;
    OperationStatus m_status;
    QTimer m_reconnectTimer, m_advanceTimer;
    SetupRequest m_request;

    struct Discovery {
        bool active = false;
        QString error;
    } m_discovery;

    struct Management {
        enum Phase {
            Running,
            NeedsRetry,
            Installed
        };

        ManagementRequest request;
        Phase phase;
        QString error;
    };

    std::optional<Management> m_management;
    QString m_pairingError;
    QTimer m_storageTimeout;
};

#endif // OXYGEN_OPERATIONCONTROLLER_H
