#ifndef OXYGEN_MTPSTORAGE_H
#define OXYGEN_MTPSTORAGE_H

#include "devices/kindleusb.h"
#include "storageaccess.h"

#include <QObject>

#include <memory>
#include <optional>

struct MtpDetails {
    StorageCapacity capacity;
    quint32 storageId = 0;
    quint64 sessionId = 0;

    bool operator==(const MtpDetails &other) const
    {
        return storageId == other.storageId && sessionId == other.sessionId &&
               capacity.available == other.capacity.available &&
               capacity.total == other.capacity.total &&
               capacity.writable == other.capacity.writable;
    }
};

struct MtpStatus {
    enum State {
        Unprobed,
        NoMtp,
        Idle,
        Ready,
        Unavailable,
        Released
    };

    State state = Unprobed;
    QString connection, firmware, session, storageKey, message;
    MtpDetails details;

    bool detected() const { return state != Unprobed && state != NoMtp; }

    QString code() const;
    bool operator==(const MtpStatus &other) const;
};

// Owns the shared device executor; MTP and SSH jobs run serially on that thread.
// Discovery is asynchronous, while execute/release are called directly by jobs.
// DeviceSession supplies the shared USB inventory. Jobs use storage primitives;
// recipes, verification and filler policy belong to the shared operation layer.
class MtpStorage : public QObject
{
    Q_OBJECT
  public:
    explicit MtpStorage(bool enabled, QObject *parent = nullptr);
    ~MtpStorage() override;
    std::optional<MtpStatus> status(const QString &id, const QString &connection) const;
    QObject *executor() const;
    void setEnabled(bool enabled);
    void refresh(bool retryFailed = false);
    void pauseDiscovery(bool paused);
    void setInventory(const QList<UsbKindle> &devices);
    void cancel();
    void setDevice(const QString &deviceId);
    void execute(const StorageBinding &binding, const StorageWork &work, StorageJobContext context);
    void release(const StorageBinding &binding, StorageJobContext context);

  signals:
    void changed();

  private:
    struct Private;
    std::unique_ptr<Private> m_private;
};

#endif // OXYGEN_MTPSTORAGE_H
