#ifndef OXYGEN_DEVICESESSION_H
#define OXYGEN_DEVICESESSION_H

#include "devicemounter.h"
#include "kindledetector.h"
#include "storage/mtpstorage.h"

#include <QHash>
#include <QStringList>

#include <optional>

// Owns discovery, physical selection and transport sessions. A binding survives
// disconnects; another reader cannot inherit the active workflow's operations.
class DeviceSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(DeviceInfo current READ current NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool identityPending READ identityPending NOTIFY changed)
    Q_PROPERTY(bool firmwareEntryAllowed READ firmwareEntryAllowed NOTIFY changed)
    Q_PROPERTY(bool mtpFirmwareEntryAllowed READ mtpFirmwareEntryAllowed NOTIFY changed)
  public:
    explicit DeviceSession(bool physical, QObject *parent = nullptr);
    void setPhysical(bool enabled);
    void setFixtureRoot(const QString &path);
    void setFixtureDevice(const DeviceInfo &device);
    Q_INVOKABLE void refresh(bool retryMount = false);
    Q_INVOKABLE bool select(const QString &id);
    Q_INVOKABLE static QStringList firmwareVersions(const QString &model);

    const QString &boundIdentity() const { return m_boundIdentity; }

    void bind(const QString &identity, const QString &session, bool locked);
    bool matchesBinding(const DeviceInfo &device) const;

    const DeviceInfo &current() const { return m_current; }

    const QList<DeviceInfo> &devices() const { return m_devices; }
    int count() const { return m_devices.size(); }
    const DeviceInfo *observed() const;

    QString selectedId() const { return m_selected; }

    StorageTransport transport() const { return m_transport; }

    bool identityPending() const;
    bool firmwareEntryAllowed() const;
    void confirmFirmware(const QString &version);
    bool mtpFirmwareEntryAllowed() const;
    Q_INVOKABLE QString mtpFirmwareError(const QString &version) const;
    Q_INVOKABLE bool confirmMtpFirmware(const QString &version);
    bool pairedStorage(const QString &session, const QString &identity) const;
    bool holdMount(const DeviceInfo &expected);

    MtpStorage &mtp() { return m_mtp; }

  signals:
    void changed();
    void selected(const DeviceInfo &device);
    void storageChanged();

  private:
    void scheduleRefresh();
    void update();
    bool applySelection(const DeviceInfo &device);
    void updateSelection();
    void setCurrent(const DeviceInfo &device);
    void applyConfirmedFirmware(QList<DeviceInfo> &devices);
    void applyEnteredMtpFirmware(QList<DeviceInfo> &devices);
    KindleDetector m_detector;
    DeviceMounter m_mounter;
    MtpStorage m_mtp;
    QTimer m_updateTimer;
    QList<DeviceInfo> m_devices;
    DeviceInfo m_current;
    struct {
        QString id, model, version;
    } m_confirmedFirmware;
    struct MtpFirmwareEntry {
        QString connection, model, version;
    };
    QHash<QString, MtpFirmwareEntry> m_enteredMtpFirmware;
    QString m_selected, m_boundIdentity, m_boundSession;
    StorageTransport m_transport = StorageTransport::None;
    bool m_physical = false, m_locked = false;
    std::optional<QList<DeviceInfo>> m_fixtureDevices;
};

#endif // OXYGEN_DEVICESESSION_H
