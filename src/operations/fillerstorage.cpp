#include "fillerstorage.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <cstring>
#include <optional>

namespace
{
constexpr QLatin1StringView folder("oxygen-filler");
constexpr qint64 maximumManifestBytes = 64LL * 1024;
constexpr qint64 progressIntervalMs = 100;
constexpr qint64 minimumFree = 50LL * 1000 * 1000;
constexpr qint64 chunkSize = 64LL * 1024 * 1024;

void require(bool condition, const QString &message)
{
    if (!condition) {
        throw StorageFailure{message};
    }
}

std::optional<QList<StorageEntry>> ownedFiles(StorageAccess &storage, StorageJobContext &context)
{
    const auto directory = storage.stat(folder);
    if (!directory.exists()) {
        return QList<StorageEntry>{};
    }
    if (!directory.directory()) {
        return std::nullopt;
    }
    auto entries = storage.list(folder);
    if (entries.isEmpty()) {
        return entries;
    }
    const auto index = storage.stat(FillerStorage::manifestPath);
    if (!index.file() || index.size > maximumManifestBytes ||
        QJsonDocument::fromJson(storage.read(FillerStorage::manifestPath, maximumManifestBytes))
                .object()
                .value("owner") != "Oxygen") {
        return std::nullopt;
    }
    static const QRegularExpression pattern(R"(\Aoxygen-filler/filler-[0-9]{4,8}\.bin\z)");
    entries.removeIf([&](const StorageEntry &file) {
        context.check();
        return !file.file() || !pattern.match(file.path).hasMatch();
    });
    return entries;
}

class ZeroSource final : public QIODevice
{
  public:
    ZeroSource() { open(QIODevice::ReadOnly); }

    bool isSequential() const override { return true; }

  protected:
    qint64 readData(char *data, qint64 length) override
    {
        std::memset(data, 0, size_t(length));
        return length;
    }

    qint64 writeData(const char *, qint64) override { return -1; }
};

void clearUpdates(StorageAccess &storage, StorageJobContext &context)
{
    require(storage.capacity().writable,
            QCoreApplication::translate("FillerManager", "The selected storage is not writable."));
    for (const auto &entry : storage.list({})) {
        context.check();
        if (QDir::match({"update*.bin", "update.bin.tmp.partial"}, entry.path)) {
            require(entry.file(),
                    QCoreApplication::translate(
                        "FillerManager", "Only regular downloaded-update files can be removed."));
            storage.remove(entry);
        }
    }
}

void createFiles(StorageAccess &storage, StorageJobContext &context)
{
    qint64 free = storage.capacity().available;
    require(free >= minimumFree,
            QCoreApplication::translate("FillerManager",
                                        "Free at least 50 MB before preparing storage."));
    if (free > FillerStatus::targetFreeBytes &&
        !storage.stat(FillerStorage::manifestPath).exists()) {
        storage.mkdir(folder);
        QBuffer source;
        source.setData(FillerStorage::manifestContents);
        source.open(QIODevice::ReadOnly);
        storage.write(FillerStorage::manifestPath,
                      source,
                      source.size(),
                      StorageAccess::ReplaceMode::CreateOnly);
        free = storage.capacity().available;
    }
    const qint64 total = qMax(qint64(0), free - FillerStatus::targetFreeBytes);
    qint64 done = 0;
    int number = 0;
    qint64 lastReport = -progressIntervalMs;
    QElapsedTimer clock;
    clock.start();
    while (free > FillerStatus::targetFreeBytes) {
        context.check();
        QString path;
        do {
            path = FillerStorage::filePath(++number);
        } while (storage.stat(path).exists());
        const qint64 amount = qMin(chunkSize, free - FillerStatus::targetFreeBytes);
        ZeroSource source;
        storage.write(
            path, source, amount, StorageAccess::ReplaceMode::CreateOnly, [&](qint64 written) {
                const auto elapsed = clock.elapsed();
                if (!context.report || elapsed - lastReport < progressIntervalMs) {
                    return;
                }
                lastReport = elapsed;
                const auto transferred = done + written;
                const auto left = qMax(qint64(0), total - transferred);
                const auto eta =
                    transferred > 0
                        ? qint64(double(left) / double(transferred) * double(elapsed) / 1000.0)
                        : -1;
                context.report(
                    {transferred,
                     total,
                     QCoreApplication::translate("FillerManager", "Creating filler files…"),
                     eta});
            });
        done += amount;
        const auto remaining = storage.capacity().available;
        require(remaining < free,
                QCoreApplication::translate(
                    "FillerManager",
                    "Storage did not update its free-space report. Creation stopped."));
        require(
            remaining >= minimumFree,
            QCoreApplication::translate(
                "FillerManager", "Free space fell below 50 MB. Remove filler files and retry."));
        free = remaining;
    }
    if (context.report) {
        context.report(
            {done, total, QCoreApplication::translate("FillerManager", "Storage is ready.")});
    }
}
} // namespace

QString FillerStorage::filePath(int number)
{
    return QStringLiteral("oxygen-filler/filler-%1.bin").arg(number, 4, 10, QChar('0'));
}

FillerSpace
FillerStorage::run(FillerStatus::Action action, StorageAccess &storage, StorageJobContext &context)
{
    context.check();
    auto files = ownedFiles(storage, context);
    if (Filler::writesStorage(action)) {
        if (!files) {
            throw StorageFailure{QCoreApplication::translate(
                "FillerManager",
                "The filler folder has no valid Oxygen record. Its contents were left untouched.")};
        }
        clearUpdates(storage, context);
        if (action == FillerStatus::Action::Create) {
            createFiles(storage, context);
        } else {
            for (const auto &file : *files) {
                context.check();
                storage.remove(file);
            }
        }
        files = ownedFiles(storage, context);
    }
    const auto capacity = storage.capacity();
    FillerSpace space{capacity.writable && files.has_value(), capacity.available, 0};
    if (files) {
        for (const auto &file : *files) {
            space.ownedBytes += file.size;
        }
    }
    return space;
}
