#ifndef OXYGEN_STORAGEACCESS_H
#define OXYGEN_STORAGEACCESS_H

#include <QByteArray>
#include <QIODevice>
#include <QList>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

// These values cross the worker boundary. No recipe, workflow or UI state does.
struct StorageBinding {
    QString deviceId;
    QString storageKey; // Exact MTP session/storage token, never only a USB identity.
    QString root;       // Canonical mount root for filesystem access.
    QByteArray volume;  // Expected mounted volume identity; empty only for host fixtures.
};

struct StorageEntry {
    enum class Kind : std::uint8_t {
        Missing,
        File,
        Directory
    };
    QString path;
    Kind kind = Kind::Missing;
    qint64 size = 0;
    QByteArray identity; // Adapter-owned token checked again before removal.
    qint64 modified = 0;

    bool exists() const { return kind != Kind::Missing; }

    bool file() const { return kind == Kind::File; }

    bool directory() const { return kind == Kind::Directory; }
};

struct StorageCapacity {
    qint64 available = -1;
    qint64 total = -1;
    bool writable = false;
};

struct StorageFailure {
    QString message;
};

struct StorageCancelled {
};

struct StorageProgress {
    Q_GADGET
    Q_PROPERTY(qint64 completed MEMBER completed)
    Q_PROPERTY(qint64 total MEMBER total)
    Q_PROPERTY(QString message MEMBER message)
    Q_PROPERTY(qint64 etaSeconds MEMBER etaSeconds)
  public:
    qint64 completed = 0;
    qint64 total = 0;
    QString message;
    qint64 etaSeconds = -1;
};

struct StorageOutcome {
    QString error;
    bool cancelled = false;

    bool succeeded() const { return error.isEmpty() && !cancelled; }
};

struct StorageJobContext {
    std::shared_ptr<std::atomic_bool> cancelled;
    std::function<void(const StorageProgress &)> report;

    void check() const
    {
        if (cancelled && cancelled->load(std::memory_order_relaxed)) {
            throw StorageCancelled{};
        }
    }
};

// Synchronous primitives, called only within one worker job. Paths are relative
// to the bound storage; empty means root for stat/list/mkdir. Writes require a
// declared length and cannot remove directories. Removal never recurses.
class StorageAccess
{
  public:
    enum class ReplaceMode : std::uint8_t {
        CreateOnly,
        ReplaceFile
    };
    using TransferProgress = std::function<void(qint64)>;
    virtual ~StorageAccess() = default;
    virtual StorageCapacity capacity() = 0;
    virtual StorageEntry stat(const QString &path) = 0;
    virtual QList<StorageEntry> list(const QString &directory) = 0;
    virtual QByteArray read(const QString &path, qint64 maximumBytes) = 0;
    virtual void mkdir(const QString &path) = 0;
    virtual void write(const QString &path,
                       QIODevice &source,
                       qint64 size,
                       ReplaceMode mode,
                       TransferProgress progress = {}) = 0;
    virtual void remove(const StorageEntry &expected) = 0;
};

using StorageWork = std::function<void(StorageAccess &, StorageJobContext &)>;

#endif // OXYGEN_STORAGEACCESS_H
