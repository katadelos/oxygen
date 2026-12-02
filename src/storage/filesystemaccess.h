#ifndef OXYGEN_FILESYSTEMACCESS_H
#define OXYGEN_FILESYSTEMACCESS_H

#include "storageaccess.h"

class QFileDevice;

// Runs on the device worker. Qt owns filesystem I/O and atomic replacement;
// each operation checks its selected volume and relative destination.
class FilesystemAccess : public StorageAccess
{
  public:
    FilesystemAccess(StorageBinding binding, StorageJobContext &context);
    StorageCapacity capacity() override;
    StorageEntry stat(const QString &path) override;
    QList<StorageEntry> list(const QString &path) override;
    QByteArray read(const QString &path, qint64 maximumBytes) override;
    void mkdir(const QString &path) override;
    void write(const QString &path,
               QIODevice &source,
               qint64 size,
               ReplaceMode mode,
               TransferProgress progress = {}) override;
    void remove(const StorageEntry &expected) override;

  protected:
    virtual void copyContents(QIODevice &source,
                              QFileDevice &target,
                              qint64 size,
                              const TransferProgress &progress);
    virtual void requireVolume() const;
    StorageJobContext &m_context;

  private:
    StorageBinding m_binding;
    QString resolve(const QString &path) const;
};

#endif // OXYGEN_FILESYSTEMACCESS_H
