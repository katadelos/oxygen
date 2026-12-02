#ifndef OXYGEN_DEVICESESSION_H
#define OXYGEN_DEVICESESSION_H

#include "devicemounter.h"
#include "kindledetector.h"
#include "storage/mtpstorage.h"

#include <QHash>
#include <QStringList>

#include <optional>

enum class StorageTransport : quint8 {
    None,
    Filesystem,
    Mtp
};

struct DeviceInfo {
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString connection MEMBER connection)
    Q_PROPERTY(QString model MEMBER model)
    Q_PROPERTY(QString firmware MEMBER firmware)
    Q_PROPERTY(QString enteredFirmware MEMBER enteredFirmware)
    Q_PROPERTY(QString session MEMBER session)
    Q_PROPERTY(QString root MEMBER root)
    Q_PROPERTY(QString status MEMBER status)
    Q_PROPERTY(QString mountError MEMBER mountError)
    Q_PROPERTY(QString mountMessage MEMBER mountMessage)
    Q_PROPERTY(bool mounting MEMBER mounting)
    Q_PROPERTY(bool present READ present)
    Q_PROPERTY(bool identified READ identified)
    Q_PROPERTY(bool storageReady READ storageReady)
  public:
    QString id, connection, model, firmware, enteredFirmware, session, root, status;
    QByteArray volume;
    StorageTransport transport = StorageTransport::None;
    bool mounting = false;
    QString mountError, mountMessage;
    QVariantMap attributes;

    bool present() const { return !id.isEmpty(); }

    bool identified() const { return !model.isEmpty() && model != "UNKNOWN"; }

    bool storageReady() const;
    StorageBinding storageBinding() const;
    bool sameStorage(const DeviceInfo &other) const;
    static DeviceInfo fromVariant(const QVariantMap &value);
};

// Owns discovery, physical selection and transport sessions. A binding survives
// disconnects; another reader cannot inherit the active workflow's operations.
class DeviceSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(DeviceInfo current READ current NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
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

    const DeviceInfo &current() const { return m_current; }

    QVariantList devices() const { return m_devices; }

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
    bool matchesBinding(const DeviceInfo &device) const;
    void applyConfirmedFirmware(QVariantList &devices);
    void applyEnteredMtpFirmware(QVariantList &devices);
    KindleDetector m_detector;
    DeviceMounter m_mounter;
    MtpStorage m_mtp;
    QTimer m_updateTimer;
    QVariantList m_devices;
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
    std::optional<QVariantList> m_fixtureDevices;
};

#endif // OXYGEN_DEVICESESSION_H
