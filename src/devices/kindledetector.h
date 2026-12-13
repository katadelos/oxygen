#ifndef OXYGEN_KINDLEDETECTOR_H
#define OXYGEN_KINDLEDETECTOR_H

#include "kindleusb.h"
#include "storage/mtpstorage.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <optional>

class QThread;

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
    Q_PROPERTY(bool firmwareFromSettings MEMBER firmwareFromSettings)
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
    QString name, storageKey, statusText;
    bool fixture = false, firmwareFromSettings = false;
    QString evidence, modelCode, usbRevision, modelEvidence, mountPath;
    qint64 storageBytes = 0;
    std::optional<MtpDetails> mtp;

    bool matches(const QString &identity, const QString &pairing) const
    {
        return (!id.isEmpty() && id == identity) || (!session.isEmpty() && session == pairing);
    }

    bool operator==(const DeviceInfo &other) const;

    bool operator!=(const DeviceInfo &other) const { return !(*this == other); }

    bool present() const { return !id.isEmpty(); }

    bool identified() const { return !model.isEmpty() && model != "UNKNOWN"; }

    bool storageReady() const;
    StorageBinding storageBinding() const;
    bool sameStorage(const DeviceInfo &other) const;
};

// Reads mounted Kindle userstores; it never mounts, modifies or ejects a device.
class KindleDetector : public QObject
{
    Q_OBJECT

  public:
    explicit KindleDetector(bool scanMountedVolumes = true, QObject *parent = nullptr);
    ~KindleDetector() override;

    const QList<DeviceInfo> &devices() const { return m_devices; }

    static DeviceInfo inspectRoot(const QString &root, const QString &name, bool fixture);

    void setScanMountedVolumes(bool enabled);
    void setFixtureRoot(const QString &root);

    void refresh();

  signals:
    void changed();
    void scanned(const QList<UsbKindle> &inventory);

  private:
    void invalidateScan();
    bool m_scanMountedVolumes;
    quint64 m_generation = 0;
    QPointer<QThread> m_scanThread;
    QString m_fixtureRoot;
    QList<DeviceInfo> m_devices;
    QTimer m_timer;
};

#endif // OXYGEN_KINDLEDETECTOR_H
