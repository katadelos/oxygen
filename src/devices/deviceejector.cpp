#include "deviceejector.h"

#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QStorageInfo>

#include <utility>

#ifdef Q_OS_LINUX
#include "diagnosticlog.h"
#include "kindleusb.h"
#include "udisks.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QThread>
#include <QVariantMap>

#include <sys/stat.h>

namespace
{
constexpr int queryTimeoutMs = 30 * 1000;

QString linuxEjectError(const QDBusMessage &reply)
{
    const QString name = reply.errorName();
    DiagnosticLog::instance().record("ERROR", "eject", "UDisks2 request failed: " + name);
    if (name.endsWith("DeviceBusy")) {
        return DeviceEjector::tr(
            "The Kindle is in use. Close files and terminals using it, then try again.");
    }
    if (name.contains("NotAuthorized") || name.endsWith("AccessDenied")) {
        return DeviceEjector::tr("Linux did not authorize safe eject. Eject the Kindle using your "
                                 "file manager, then unplug it.");
    }
    if (name.endsWith("ServiceUnknown") || name.endsWith("NameHasNoOwner") ||
        name.endsWith("Disconnected")) {
        return DeviceEjector::tr("Linux’s storage service is unavailable. Eject the Kindle using "
                                 "your file manager, then unplug it.");
    }
    if (name.endsWith("NoReply") || name.endsWith("Timeout")) {
        return DeviceEjector::tr("Linux has not confirmed safe eject. Check the Kindle in your "
                                 "file manager before unplugging it.");
    }
    return DeviceEjector::tr("Linux could not safely unmount the Kindle. Close files using it and "
                             "try again, or eject it using your file manager.");
}

QString unmountLinux(const QString &root,
                     const QByteArray &device,
                     const std::shared_ptr<std::atomic_bool> &cancelled)
{
    const auto stopped = [&] {
        return cancelled->load(std::memory_order_relaxed);
    };
    const QString changed = DeviceEjector::tr(
        "The selected Kindle’s mounted storage changed. Reconnect it before ejecting.");
    if (stopped()) {
        return {};
    }
    const QString usbIdentity = usbKindleForDisk(device);
    const auto matchingMount = [&] {
        const QFileInfo info(root);
        QStorageInfo storage(root);
        storage.refresh();
        return !root.isEmpty() && !info.isSymLink() && info.isDir() &&
               info.canonicalFilePath() == root && storage.isValid() && storage.isReady() &&
               !storage.isRoot() && storage.device() == device &&
               QFileInfo(storage.rootPath()).canonicalFilePath() == root &&
               !usbIdentity.isEmpty() && usbKindleForDisk(device) == usbIdentity;
    };
    if (!matchingMount()) {
        return changed;
    }
    // A Kindle normally exports one filesystem. Do not leave another mounted
    // filesystem on the same USB device behind while saying it is safe to unplug.
    for (const auto &volume : QStorageInfo::mountedVolumes()) {
        if (stopped()) {
            return {};
        }
        if (!volume.isValid() || !volume.isReady() || volume.isRoot()) {
            continue;
        }
        if (QFileInfo(volume.rootPath()).canonicalFilePath() != root &&
            usbKindleForDisk(volume.device()) == usbIdentity) {
            return DeviceEjector::tr("The Kindle has another mounted volume. Eject all of its "
                                     "volumes using your file manager before unplugging it.");
        }
    }
    struct stat expected{};
    if (::stat(device.constData(), &expected) != 0 || !S_ISBLK(expected.st_mode)) {
        return changed;
    }

    const auto connection = QDBusConnection::systemBus();
    if (!connection.isConnected()) {
        return DeviceEjector::tr("Linux’s storage service is unavailable. Eject the Kindle using "
                                 "your file manager, then unplug it.");
    }
    const QDBusMessage resolvedMessage = UDisks::resolveDevice(connection, device, queryTimeoutMs);
    if (stopped()) {
        return {};
    }
    if (resolvedMessage.type() == QDBusMessage::ErrorMessage) {
        return linuxEjectError(resolvedMessage);
    }
    const QDBusReply<QList<QDBusObjectPath>> resolved(resolvedMessage);
    if (!resolved.isValid() || resolved.value().size() != 1) {
        return changed;
    }
    const QString object = resolved.value().first().path();
    if (!object.startsWith(UDisks::blockObjectPrefix)) {
        return changed;
    }

    const auto blockMessage =
        UDisks::properties(connection, object, UDisks::blockInterface, queryTimeoutMs);
    if (stopped()) {
        return {};
    }
    if (blockMessage.type() == QDBusMessage::ErrorMessage) {
        return linuxEjectError(blockMessage);
    }
    const QDBusReply<QVariantMap> blockReply(blockMessage);
    const auto block = blockReply.value();
    if (!blockReply.isValid() || !block.contains("DeviceNumber") || !block.contains("HintSystem") ||
        block.value("DeviceNumber").toULongLong() != quint64(expected.st_rdev) ||
        block.value("HintSystem").toBool()) {
        return changed;
    }

    const QDBusMessage mountsMessage =
        UDisks::properties(connection, object, UDisks::filesystemInterface, queryTimeoutMs);
    if (stopped()) {
        return {};
    }
    if (mountsMessage.type() == QDBusMessage::ErrorMessage) {
        return linuxEjectError(mountsMessage);
    }
    const QDBusReply<QVariantMap> mountsReply(mountsMessage);
    const auto mounts = qdbus_cast<QList<QByteArray>>(mountsReply.value().value("MountPoints"));
    if (!mountsReply.isValid() || mounts.size() != 1) {
        return changed;
    }
    QByteArray mount = mounts.first();
    if (mount.endsWith('\0')) {
        mount.chop(1);
    }
    if (QFileInfo(QString::fromLocal8Bit(mount)).canonicalFilePath() != root || !matchingMount()) {
        return changed;
    }
    if (stopped()) {
        return {};
    }

    auto request = QDBusMessage::createMethodCall(
        UDisks::service, object, UDisks::filesystemInterface, "Unmount");
    request.setInteractiveAuthorizationAllowed(true);
    request << QVariantMap{{"force", false}};
    // This worker may wait for the desktop authorization agent or a busy USB
    // kernel call. The UI remains responsive; no forced or lazy unmount is used.
    const QDBusMessage result =
        connection.call(request, QDBus::Block, UDisks::interactiveTimeoutMs);
    if (result.type() == QDBusMessage::ErrorMessage) {
        return linuxEjectError(result);
    }
    return {};
}
} // namespace
#endif

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#include <DiskArbitration/DiskArbitration.h>

struct DeviceEjector::Operation {
    QPointer<DeviceEjector> owner;
    quint64 generation;
    DASessionRef session = nullptr;
    DADiskRef disk = nullptr;

    ~Operation()
    {
        if (session) {
            DASessionUnscheduleFromRunLoop(session, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
        }
        if (disk) {
            CFRelease(disk);
        }
        if (session) {
            CFRelease(session);
        }
    }

    bool current() const { return owner && owner->m_generation == generation; }

    static QString reason(DADissenterRef dissenter)
    {
        const CFStringRef message = DADissenterGetStatusString(dissenter);
        return message
                   ? QString::fromCFString(message)
                   : QStringLiteral("0x%1").arg(quint32(DADissenterGetStatus(dissenter)), 0, 16);
    }

    static void unmounted(DADiskRef, DADissenterRef dissenter, void *context)
    {
        auto *operation = static_cast<Operation *>(context);
        if (!operation->current()) {
            delete operation;
            return;
        }
        if (dissenter) {
            operation->owner->complete(
                operation->generation,
                DeviceEjector::tr(
                    "Could not safely unmount the Kindle: %1. Close files using it and retry.")
                    .arg(reason(dissenter)));
            delete operation;
            return;
        }
        // Keep the retained DA disk object rather than looking up a possibly reused BSD name.
        DADiskEject(operation->disk, kDADiskEjectOptionDefault, &Operation::ejected, operation);
    }

    static void ejected(DADiskRef, DADissenterRef dissenter, void *context)
    {
        auto *operation = static_cast<Operation *>(context);
        if (operation->current()) {
            operation->owner->complete(
                operation->generation,
                dissenter
                    ? DeviceEjector::tr("The Kindle was unmounted, but could not be ejected: %1.")
                          .arg(reason(dissenter))
                    : QString());
        }
        delete operation;
    }
};
#endif

DeviceEjector::DeviceEjector(QObject *parent) : QObject(parent)
{
}

DeviceEjector::~DeviceEjector()
{
    cancel();
}

void DeviceEjector::cancel()
{
    ++m_generation;
    if (m_cancelled) {
        m_cancelled->store(true, std::memory_order_relaxed);
    }
    m_done = {};
}

void DeviceEjector::complete(quint64 generation, const QString &error)
{
    if (generation == m_generation && m_done) {
        auto done = std::move(m_done);
        done(error);
    }
}

void DeviceEjector::eject(const QString &root, const QByteArray &expectedDevice, Completion done)
{
    cancel();
    const quint64 generation = m_generation;
    m_done = std::move(done);

#if defined(Q_OS_LINUX)
    if (root.isEmpty() || expectedDevice.isEmpty()) {
        complete(
            generation,
            tr("The selected Kindle’s mounted storage changed. Reconnect it before ejecting."));
        return;
    }
    m_cancelled = std::make_shared<std::atomic_bool>(false);
    const auto result = std::make_shared<QString>();
    auto *thread = QThread::create([root, expectedDevice, cancelled = m_cancelled, result] {
        *result = unmountLinux(root, expectedDevice, cancelled);
    });
    connect(
        thread,
        &QThread::finished,
        this,
        [this, generation, result] { complete(generation, *result); },
        Qt::QueuedConnection);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
#elif !defined(Q_OS_MACOS)
    complete(generation,
             tr("Automatic safe eject is unavailable on this platform. Eject the Kindle using your "
                "system’s file manager."));
#else
    const QFileInfo rootInfo(root);
    QStorageInfo storage(root);
    storage.refresh();
    static const QRegularExpression bsdDevice(QStringLiteral("^/dev/disk[0-9]+(?:s[0-9]+)*$"));
    if (root.isEmpty() || !rootInfo.isDir() || rootInfo.isSymLink() || !storage.isValid() ||
        !storage.isReady() || storage.isRoot() || expectedDevice.isEmpty() ||
        storage.device() != expectedDevice ||
        QFileInfo(storage.rootPath()).canonicalFilePath() != rootInfo.canonicalFilePath() ||
        !bsdDevice.match(QString::fromLatin1(expectedDevice)).hasMatch()) {
        complete(
            generation,
            tr("The selected Kindle’s mounted storage changed. Reconnect it before ejecting."));
        return;
    }
    auto operation = std::make_unique<Operation>();
    operation->owner = this;
    operation->generation = generation;
    operation->session = DASessionCreate(kCFAllocatorDefault);
    if (!operation->session) {
        complete(generation, tr("Could not create a macOS disk session for safe eject."));
        return;
    }
    const auto partition = DADiskCreateFromBSDName(
        kCFAllocatorDefault, operation->session, expectedDevice.constData());
    if (partition) {
        operation->disk = DADiskCopyWholeDisk(partition);
        CFRelease(partition);
    }
    if (!operation->disk) {
        complete(generation, tr("macOS could not identify the Kindle’s disk for safe eject."));
        return;
    }
    const CFDictionaryRef description = DADiskCopyDescription(operation->disk);
    const bool internal =
        description &&
        CFDictionaryGetValue(description, kDADiskDescriptionDeviceInternalKey) == kCFBooleanTrue;
    if (description) {
        CFRelease(description);
    }
    if (internal) {
        complete(generation, tr("Oxygen will not eject an internal disk."));
        return;
    }
    // Recheck the mount immediately before submitting the non-forced request.
    storage.refresh();
    if (!storage.isValid() || !storage.isReady() || storage.device() != expectedDevice ||
        QFileInfo(storage.rootPath()).canonicalFilePath() != rootInfo.canonicalFilePath()) {
        complete(generation, tr("The Kindle disconnected before safe eject could start."));
        return;
    }
    if (!operation->current()) {
        return;
    }
    DASessionScheduleWithRunLoop(operation->session, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
    auto *pending = operation.release(); // Disk Arbitration owns the callback until it replies.
    DADiskUnmount(pending->disk, kDADiskUnmountOptionWhole, &Operation::unmounted, pending);
#endif
}
