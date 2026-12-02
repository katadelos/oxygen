#include "gvfsmtp.h"

#include "filesystemaccess.h"
#include "kindledetector.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDeadlineTimer>
#include <QDir>
#include <QTemporaryFile>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>

namespace
{
QDBusMessage call(const QString &service,
                  const QString &path,
                  const QString &interface,
                  const QString &method,
                  const QVariantList &arguments = {},
                  int timeout = 3000)
{
    auto request = QDBusMessage::createMethodCall(service, path, interface, method);
    request.setAutoStartService(false);
    request.setArguments(arguments);
    return QDBusConnection::sessionBus().call(request, QDBus::Block, timeout);
}

QString volumeUri(const UsbKindle &usb)
{
    // The MTP volume monitor maps its activation URI to the kernel's exact
    // device node, including when two readers have the same product name.
    const auto response = call("org.gtk.vfs.MTPVolumeMonitor",
                               "/org/gtk/Private/RemoteVolumeMonitor",
                               "org.gtk.Private.RemoteVolumeMonitor",
                               "List");
    if (response.type() != QDBusMessage::ReplyMessage || response.arguments().size() != 3)
        return {};
    const auto volumes = response.arguments().at(1).value<QDBusArgument>();
    if (volumes.currentSignature() != "a(ssssssbbssa{ss}sa{sv})")
        return {};
    const auto device = QStringLiteral("/dev/bus/usb/%1/%2")
                            .arg(usb.busNumber, 3, 10, QLatin1Char('0'))
                            .arg(usb.deviceAddress, 3, 10, QLatin1Char('0'));
    volumes.beginArray();
    while (!volumes.atEnd()) {
        QString ignored, uri;
        bool flag;
        QMap<QString, QString> identifiers;
        QVariantMap extra;
        volumes.beginStructure();
        volumes >> ignored >> ignored >> ignored >> ignored >> ignored >> uri >> flag >> flag >>
            ignored >> ignored >> identifiers >> ignored >> extra;
        volumes.endStructure();
        if (identifiers.value("unix-device") == device && uri.startsWith("mtp://"))
            return uri;
    }
    volumes.endArray();
    return {};
}

QString stringValue(QByteArray bytes)
{
    if (bytes.endsWith('\0'))
        bytes.chop(1);
    return QString::fromUtf8(bytes);
}

QByteArray backendPath(const GvfsMtpMount &mount, const QString &relative)
{
    return ('/' + QFileInfo(mount.root).fileName() + '/' + relative).toUtf8() + '\0';
}

std::optional<GvfsMtpMount> findMount(const UsbKindle &usb)
{
    const auto uri = volumeUri(usb);
    if (uri.isEmpty())
        return {};
    const auto host = QUrl::fromPercentEncoding(uri.sliced(6).section('/', 0, 0).toUtf8());
    const auto response = call("org.gtk.vfs.Daemon",
                               "/org/gtk/vfs/mounttracker",
                               "org.gtk.vfs.MountTracker",
                               "ListMounts");
    if (response.type() != QDBusMessage::ReplyMessage || response.arguments().size() != 1)
        return {};
    const auto mounts = response.arguments().first().value<QDBusArgument>();
    if (mounts.currentSignature() != "a(sossssssbay(aya{sv})ay)")
        return {};
    mounts.beginArray();
    while (!mounts.atEnd()) {
        QString service, ignored;
        QDBusObjectPath object;
        bool visible;
        QByteArray fusePath, ignoredBytes;
        QVariantMap spec;
        mounts.beginStructure();
        mounts >> service >> object >> ignored >> ignored >> ignored >> ignored >> ignored >>
            ignored >> visible >> fusePath;
        mounts.beginStructure();
        mounts >> ignoredBytes >> spec;
        mounts.endStructure();
        mounts >> ignoredBytes;
        mounts.endStructure();
        if (stringValue(spec.value("type").toByteArray()) == "mtp" &&
            stringValue(spec.value("host").toByteArray()) == host) {
            GvfsMtpMount mount;
            mount.usb = usb;
            mount.service = service;
            mount.objectPath = object.path();
            mount.mountPoint = stringValue(fusePath);
            return mount;
        }
    }
    mounts.endArray();
    return {};
}
} // namespace

std::optional<GvfsMtpMount> mountedGvfsMtp(const UsbKindle &usb)
{
    auto mount = findMount(usb);
    if (!mount)
        return {};
    const QFileInfo directory(mount->mountPoint);
    if (mount->mountPoint.isEmpty() || !directory.isDir() ||
        directory.canonicalFilePath() != mount->mountPoint)
        throw StorageFailure{
            QCoreApplication::translate("DeviceMounter",
                                        "Kindle storage is mounted but unavailable to Oxygen. "
                                        "Check its permissions and retry.")};
    const auto areas =
        QDir(mount->mountPoint).entryInfoList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    if (areas.size() != 1 || areas.first().isSymLink())
        throw StorageFailure{
            QCoreApplication::translate("MtpStorage",
                                        "Oxygen needs one identifiable Kindle storage area. This "
                                        "MTP device reports none or more than one.")};
    mount->root = areas.first().absoluteFilePath();
    StorageJobContext context;
    FilesystemAccess storage({usb.id, {}, mount->root, {}}, context);
    mount->capacity = storage.capacity();
    mount->capacity.writable &= areas.first().isWritable();
    const auto metadata = KindleDetector::inspectRoot(mount->root, {}, false);
    mount->firmware = metadata.value("firmware").toString();
    mount->pairingSession = metadata.value("oxygenSession").toString();
    return mount;
}

bool GvfsMtpMount::isCurrent() const
{
    const auto devices = connectedUsbKindles();
    if (std::none_of(devices.cbegin(), devices.cend(), [&](const UsbKindle &other) {
            return usb.id == other.id && usb.connectionId == other.connectionId;
        }))
        return false;
    const auto current = findMount(usb);
    const QFileInfo storage(root);
    return current && current->service == service && current->objectPath == objectPath &&
           current->mountPoint == mountPoint && storage.isDir() &&
           storage.canonicalFilePath() == root;
}

void GvfsMtpMount::unmount() const
{
    // Address the original backend by its unique bus name. A reconnected
    // device cannot receive this request even if it reuses the same URI.
    if (!isCurrent())
        throw StorageFailure{QCoreApplication::translate(
            "MtpStorage",
            "The selected MTP storage session changed. Refresh the device and retry.")};
    const auto reply = call(service,
                            objectPath,
                            "org.gtk.vfs.Mount",
                            "Unmount",
                            {QString(), QVariant::fromValue(QDBusObjectPath("/")), 0U},
                            30000);
    if (reply.type() != QDBusMessage::ReplyMessage)
        throw StorageFailure{QCoreApplication::translate(
            "DeviceEjector",
            "Linux could not safely unmount the Kindle. Close files using it and try again, or "
            "eject it using your file manager.")};
}

GvfsMtpAccess::GvfsMtpAccess(const GvfsMtpMount &mount, StorageJobContext &context)
    : FilesystemAccess({mount.usb.id, {}, mount.root, {}}, context), m_mount(mount)
{
}

void GvfsMtpAccess::requireVolume() const
{
    m_context.check();
    if (!m_mount.isCurrent())
        throw StorageFailure{QCoreApplication::translate(
            "MtpStorage",
            "The selected MTP storage session changed. Refresh the device and retry.")};
}

StorageCapacity GvfsMtpAccess::capacity()
{
    auto space = FilesystemAccess::capacity();
    space.writable &= m_mount.capacity.writable;
    return space;
}

void GvfsMtpAccess::identify(StorageEntry &entry) const
{
    if (!entry.exists() || entry.path.isEmpty() || entry.path == ".")
        return;
    // The FUSE bridge may reuse its local inode when GVfs replaces an MTP
    // object under the same name. The backend exposes the device object ID.
    const auto response = call(m_mount.service,
                               m_mount.objectPath,
                               "org.gtk.vfs.Mount",
                               "QueryInfo",
                               {backendPath(m_mount, entry.path), "id::file", 0U, QString()});
    if (response.type() == QDBusMessage::ReplyMessage && response.arguments().size() == 1) {
        const auto attributes = response.arguments().first().value<QDBusArgument>();
        attributes.beginArray();
        while (!attributes.atEnd()) {
            QString name;
            quint32 status;
            QDBusVariant value;
            attributes.beginStructure();
            attributes >> name >> status >> value;
            attributes.endStructure();
            if (name == "id::file" && !value.variant().toString().isEmpty()) {
                entry.identity =
                    m_mount.service.toUtf8() + ':' + value.variant().toString().toUtf8();
                return;
            }
        }
        attributes.endArray();
    }
    throw StorageFailure{QCoreApplication::translate(
        "MtpStorage",
        "The storage entry changed before removal. Its contents were left untouched.")};
}

StorageEntry GvfsMtpAccess::stat(const QString &path)
{
    auto entry = FilesystemAccess::stat(path);
    identify(entry);
    return entry;
}

QList<StorageEntry> GvfsMtpAccess::list(const QString &path)
{
    auto entries = FilesystemAccess::list(path);
    for (auto &entry : entries)
        identify(entry);
    return entries;
}

void GvfsMtpAccess::remove(const StorageEntry &expected)
{
    const auto actual = stat(expected.path);
    if (expected.identity.isEmpty() || expected.identity != actual.identity ||
        expected.kind != actual.kind || expected.size != actual.size ||
        expected.modified != actual.modified)
        throw StorageFailure{QCoreApplication::translate(
            "MtpStorage",
            "The storage entry changed before removal. Its contents were left untouched.")};
    FilesystemAccess::remove(expected);
}

void GvfsMtpAccess::write(const QString &path,
                          QIODevice &source,
                          qint64 size,
                          ReplaceMode mode,
                          TransferProgress progress)
{
    const auto target = stat(path);
    if (size < 0 || target.directory())
        throw StorageFailure{
            QCoreApplication::translate("MtpStorage", "The storage write is invalid.")};
    if (mode == ReplaceMode::CreateOnly && target.exists())
        throw StorageFailure{QCoreApplication::translate(
            "MtpStorage", "The storage file already exists and cannot be overwritten.")};
    const auto space = capacity();
    if (!space.writable || size > space.available)
        throw StorageFailure{QCoreApplication::translate(
            "FilesystemAccess", "There is not enough writable storage for this file.")};

    // GVfs can push a complete file with standard SendObject, even when the
    // Kindle lacks the Android partial-write extension used by the FUSE bridge.
    QTemporaryFile staged;
    if (!staged.open())
        throw StorageFailure{QCoreApplication::translate(
            "FilesystemAccess", "The storage file could not be opened for writing.")};
    copyContents(source, staged, size, {});
    if (!staged.flush())
        throw StorageFailure{QCoreApplication::translate("FilesystemAccess",
                                                         "The storage file could not be saved.")};
    const auto stagedPath = QFile::encodeName(staged.fileName()) + '\0';
    mkdir(QFileInfo(path).path());
    requireVolume();
    const auto destination = backendPath(m_mount, path);
    constexpr unsigned int gioCopyOverwrite = 1;
    const unsigned int flags = mode == ReplaceMode::ReplaceFile ? gioCopyOverwrite : 0;
    // The backend checks the destination and applies the overwrite flag while
    // holding its MTP lock. Keep the staged source until the transfer returns.
    const auto result = call(
        m_mount.service,
        m_mount.objectPath,
        "org.gtk.vfs.Mount",
        "Push",
        {destination, stagedPath, false, flags, QVariant::fromValue(QDBusObjectPath("/")), false},
        30 * 60 * 1000);
    m_context.check();
    if (result.type() != QDBusMessage::ReplyMessage)
        throw StorageFailure{QCoreApplication::translate(
            "MtpStorage",
            "The file transfer did not finish. Reconnect your Kindle and retry this step.")};
    // Push bypasses FUSE. Refresh its cached attributes even for same-sized
    // replacements, so the next POSIX access sees the device's current object.
    const auto local = QFile::encodeName(QDir(m_mount.root).filePath(path));
    QDeadlineTimer deadline(2000);
    struct statx confirmed{};
    for (;;) {
        requireVolume();
        const int rc = ::statx(AT_FDCWD,
                               local.constData(),
                               AT_SYMLINK_NOFOLLOW | AT_STATX_FORCE_SYNC,
                               STATX_BASIC_STATS,
                               &confirmed);
        if (rc == 0 && S_ISREG(confirmed.stx_mode) && confirmed.stx_size == quint64(size))
            break;
        if (deadline.hasExpired() || (rc != 0 && errno != ENOENT))
            throw StorageFailure{QCoreApplication::translate(
                "MtpStorage", "The Kindle did not confirm the transferred file’s size.")};
        QThread::msleep(50);
    }
    if (progress)
        progress(size);
}
