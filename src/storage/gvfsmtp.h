#ifndef OXYGEN_GVFSMTP_H
#define OXYGEN_GVFSMTP_H

#include "devices/kindleusb.h"
#include "filesystemaccess.h"

#include <optional>

struct GvfsMtpMount {
    UsbKindle usb;
    QString service, objectPath, mountPoint, root, firmware, pairingSession;
    StorageCapacity capacity;

    bool isCurrent() const;
    void unmount() const;
};

// No value means the desktop has no matching mount. An unusable existing
// mount raises StorageFailure so discovery does not claim its USB interface.
std::optional<GvfsMtpMount> mountedGvfsMtp(const UsbKindle &usb);

class GvfsMtpAccess final : public FilesystemAccess
{
  public:
    GvfsMtpAccess(const GvfsMtpMount &mount, StorageJobContext &context);
    StorageCapacity capacity() override;
    StorageEntry stat(const QString &path) override;
    QList<StorageEntry> list(const QString &path) override;
    void remove(const StorageEntry &expected) override;
    void write(const QString &path,
               QIODevice &source,
               qint64 size,
               ReplaceMode mode,
               TransferProgress progress = {}) override;

  private:
    void requireVolume() const override;
    void identify(StorageEntry &entry) const;
    const GvfsMtpMount &m_mount;
};

#endif // OXYGEN_GVFSMTP_H
