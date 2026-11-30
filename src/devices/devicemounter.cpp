#include "devicemounter.h"

#include "diagnosticlog.h"
#include "kindleusb.h"

#include <QHash>
#include <QMap>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QThread>

#include <utility>

#ifdef Q_OS_LINUX
#include "udisks.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include <sys/stat.h>
#endif

namespace
{
struct MountControl {
    QMutex mutex;
    bool enabled = false;
    quint64 generation = 0;
    QSet<QString> held;
    QHash<QString, QString> failures;
    QString activeMount;
};

QString instanceKey(const QString &id, const QString &connection)
{
    return id + '\n' + connection;
}

#ifdef Q_OS_LINUX
constexpr int queryTimeoutMs = 10 * 1000;

QString mountError(const QString &name)
{
    if (name.contains("NotAuthorized") || name.endsWith("AccessDenied"))
        return DeviceMounter::tr("Linux did not authorize access to Kindle storage. Allow the "
                                 "storage request and retry.");
    if (name.endsWith("ServiceUnknown") || name.endsWith("NameHasNoOwner") ||
        name.endsWith("Disconnected"))
        return DeviceMounter::tr(
            "Linux’s storage service is unavailable. Start UDisks2 and retry.");
    if (name.endsWith("DeviceBusy"))
        return DeviceMounter::tr("Kindle storage is in use. Close other apps using it and retry.");
    if (name.endsWith("NoReply") || name.endsWith("Timeout"))
        return DeviceMounter::tr(
            "Linux has not confirmed access to Kindle storage. Reconnect your Kindle and retry.");
    return DeviceMounter::tr(
        "Linux could not open Kindle storage. Reconnect your Kindle and retry.");
}

bool userstoreType(const QByteArray &type)
{
    return type == "vfat" || type == "exfat";
}

struct StorageTarget {
    UsbKindle usb;
    QByteArray device;
    quint64 deviceNumber = 0;
    QString object;
};

bool sameInstance(const StorageTarget &target)
{
    struct stat info{};
    return ::stat(target.device.constData(), &info) == 0 && S_ISBLK(info.st_mode) &&
           quint64(info.st_rdev) == target.deviceNumber &&
           usbKindleForDisk(target.device) == target.usb.id &&
           usbKindleConnectionForDisk(target.device) == target.usb.connectionId;
}

QVariantMap mountedState(const StorageTarget &target)
{
    for (const auto &volume : QStorageInfo::mountedVolumes()) {
        if (!volume.isValid() || !volume.isReady() || volume.isRoot() ||
            volume.device() != target.device || !userstoreType(volume.fileSystemType()))
            continue;
        if (!sameInstance(target))
            return {};
        const QString path = QFileInfo(volume.rootPath()).canonicalFilePath();
        if (path.isEmpty())
            continue;
        const QString error =
            volume.isReadOnly()
                ? DeviceMounter::tr(
                      "Kindle storage is read-only. Reconnect it and retry before adding files.")
                : QString();
        return {{"mountPath", path},
                {"mountError", error},
                {"mountMessage",
                 error.isEmpty() ? DeviceMounter::tr("Kindle storage is available.") : QString()}};
    }
    return {};
}
#endif
} // namespace

class DeviceMountScan final : public QThread
{
    Q_OBJECT
  public:
    DeviceMountScan(std::shared_ptr<MountControl> control,
                    quint64 generation,
                    QList<UsbKindle> devices)
        : m_control(std::move(control)), m_generation(generation), m_usbDevices(std::move(devices))
    {
    }

  signals:
    void updated(const QVariantMap &);

  private:
    void run() override
    {
#ifdef Q_OS_LINUX
        scan();
#endif
    }

    bool current() const
    {
        const QMutexLocker lock(&m_control->mutex);
        return m_control->enabled && m_control->generation == m_generation;
    }

#ifdef Q_OS_LINUX
    bool held(const QString &key) const
    {
        const QMutexLocker lock(&m_control->mutex);
        return m_control->held.contains(key);
    }

    QString failure(const QString &key) const
    {
        const QMutexLocker lock(&m_control->mutex);
        return m_control->failures.value(key);
    }

    void fail(const QString &key, const QString &error, const QString &detail)
    {
        bool first;
        {
            const QMutexLocker lock(&m_control->mutex);
            first = !m_control->failures.contains(key);
            m_control->failures.insert(key, error);
        }
        if (first)
            DiagnosticLog::instance().record("ERROR", "mount", detail);
    }

    void clearFailure(const QString &key)
    {
        const QMutexLocker lock(&m_control->mutex);
        m_control->failures.remove(key);
    }

    QVariantMap m_records;

    void publish(const QString &key, const QVariantMap &fields)
    {
        auto record = m_records.value(key).toMap();
        record.insert(fields);
        m_records.insert(key, record);
        emit updated(m_records);
    }

    void reportFailure(const QString &key, const QString &error, const QString &detail)
    {
        fail(key, error, detail);
        publish(key, {{"mountError", error}, {"mountMessage", QString()}, { "mountBusy", false }});
    }

    void publishMounted(const QString &key, QVariantMap fields)
    {
        const auto error = fields.value("mountError").toString();
        if (error.isEmpty())
            clearFailure(key);
        else
            fail(key, error, "Kindle storage is read-only");
        fields.insert("mountBusy", false);
        publish(key, fields);
    }

    QList<StorageTarget> storageTargets()
    {
        QHash<QString, UsbKindle> usbDevices;
        for (const auto &usb : std::as_const(m_usbDevices)) {
            if (!usb.connectionId.isEmpty() && usb.busNumber && usb.deviceAddress)
                usbDevices.insert(usb.id, usb);
        }
        QList<StorageTarget> targets;
        for (const auto &entry :
             QDir("/sys/class/block").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (!current())
                break;
            const QByteArray device = QFile::encodeName("/dev/" + entry.fileName());
            const auto usb = usbDevices.constFind(usbKindleForDisk(device));
            struct stat info{};
            if (usb != usbDevices.cend() && ::stat(device.constData(), &info) == 0 &&
                S_ISBLK(info.st_mode))
                targets.append({*usb, device, quint64(info.st_rdev), {}});
        }
        return targets;
    }

    void scan()
    {
        const auto targets = storageTargets();
        const auto bus = QDBusConnection::systemBus();
        QMap<QString, QList<StorageTarget>> unmounted;
        QSet<QString> mountedKeys;
        for (auto target : targets) {
            if (!current())
                return;
            const QString key = instanceKey(target.usb.id, target.usb.connectionId);
            if (!m_records.contains(key)) {
                m_records.insert(key,
                                 QVariantMap{{"mountBusy", false},
                                             {"mountPath", QString()},
                                             {"mountMessage", QString()},
                                             { "mountError",
                                               QString() }});
            }
            const auto mounted = mountedState(target);
            if (!mounted.isEmpty()) {
                mountedKeys.insert(key);
                publishMounted(key, mounted);
            } else if (!held(key) && !mountedKeys.contains(key) && canMount(bus, target, key)) {
                unmounted[key].append(target);
            }
        }

        for (const auto &[key, candidates] : std::as_const(unmounted).asKeyValueRange()) {
            if (!current())
                return;
            if (mountedKeys.contains(key) || held(key))
                continue;
            if (candidates.size() == 1) {
                mount(bus, candidates.first(), key);
            } else {
                reportFailure(
                    key,
                    DeviceMounter::tr("The Kindle exposes multiple storage volumes. Mount its main "
                                      "storage using your file manager."),
                    "Multiple Kindle filesystems prevent automatic mounting");
            }
        }
        emit updated(m_records);
    }

    bool canMount(const QDBusConnection &bus, StorageTarget &target, const QString &key)
    {
        const auto previousError = failure(key);
        if (!previousError.isEmpty()) {
            publish(key, {{ "mountError", previousError }});
            return false;
        }
        if (!bus.isConnected()) {
            reportFailure(key, mountError("Disconnected"), "UDisks2 system bus unavailable");
            return false;
        }
        const auto resolvedMessage = UDisks::resolveDevice(bus, target.device, queryTimeoutMs);
        if (!current())
            return false;
        if (resolvedMessage.type() == QDBusMessage::ErrorMessage) {
            const QString error = mountError(resolvedMessage.errorName());
            reportFailure(
                key, error, "UDisks2 device lookup failed: " + resolvedMessage.errorName());
            return false;
        }
        const QDBusReply<QList<QDBusObjectPath>> resolved(resolvedMessage);
        if (!resolved.isValid() || resolved.value().size() != 1)
            return false;
        target.object = resolved.value().first().path();
        if (!target.object.startsWith(UDisks::blockObjectPrefix))
            return false;
        const QDBusReply<QVariantMap> blockReply(
            UDisks::properties(bus, target.object, UDisks::blockInterface, queryTimeoutMs));
        if (!current())
            return false;
        if (!blockReply.isValid()) {
            const QString error = mountError(blockReply.error().name());
            reportFailure(
                key, error, "UDisks2 storage properties failed: " + blockReply.error().name());
            return false;
        }
        const auto block = blockReply.value();
        if (!block.contains("DeviceNumber") ||
            block.value("DeviceNumber").toULongLong() != target.deviceNumber ||
            !block.contains("HintSystem") || block.value("HintSystem").toBool() ||
            !block.contains("HintIgnore") || block.value("HintIgnore").toBool() ||
            block.value("IdUsage").toString() != "filesystem" ||
            !userstoreType(block.value("IdType").toByteArray()) || !sameInstance(target))
            return false;
        if (!block.contains("ReadOnly") || block.value("ReadOnly").toBool()) {
            const QString error = DeviceMounter::tr(
                "Kindle storage is read-only. Reconnect it and retry before adding files.");
            reportFailure(key, error, "Kindle storage is read-only");
            return false;
        }
        return true;
    }

    void mount(const QDBusConnection &bus, const StorageTarget &target, const QString &key)
    {
        const QDBusReply<QVariantMap> fsReply(
            UDisks::properties(bus, target.object, UDisks::filesystemInterface, queryTimeoutMs));
        if (!current())
            return;
        if (!fsReply.isValid() || !fsReply.value().contains("MountPoints")) {
            const QString error = mountError(fsReply.error().name());
            reportFailure(key, error, "UDisks2 filesystem properties unavailable");
            return;
        }
        const auto mounts = qdbus_cast<QList<QByteArray>>(fsReply.value().value("MountPoints"));
        if (!mounts.isEmpty()) {
            const auto mounted = mountedState(target);
            if (!mounted.isEmpty())
                publish(key, mounted);
            else {
                const QString error =
                    DeviceMounter::tr("Kindle storage is mounted but unavailable to Oxygen. "
                                      "Check its permissions and retry.");
                reportFailure(key, error, "Mounted Kindle storage is unavailable");
            }
            return;
        }
        if (!sameInstance(target))
            return;
        {
            const QMutexLocker lock(&m_control->mutex);
            if (!m_control->enabled || m_control->generation != m_generation ||
                m_control->held.contains(key))
                return;
            m_control->activeMount = key;
        }
        publish(key,
                {{"mountBusy", true},
                 {"mountError", QString()},
                 { "mountMessage",
                   DeviceMounter::tr("Opening Kindle storage…") }});
        DiagnosticLog::instance().record(
            "INFO", "mount", "Opening recognized Kindle storage with UDisks2");
        auto request = QDBusMessage::createMethodCall(
            UDisks::service, target.object, UDisks::filesystemInterface, "Mount");
        request.setInteractiveAuthorizationAllowed(true);
        request << QVariantMap{{"options", "rw"}};
        const QDBusMessage mountedMessage =
            bus.call(request, QDBus::Block, UDisks::interactiveTimeoutMs);
        {
            const QMutexLocker lock(&m_control->mutex);
            m_control->activeMount.clear();
        }
        // Publish even if a hold arrived while Mount was in flight: the
        // caller waiting to eject can now proceed without a remount race.
        if (!current())
            return;
        if (!sameInstance(target)) {
            publish(key, {{ "mountBusy", false }});
            return;
        }
        const auto mounted = mountedState(target);
        if (!mounted.isEmpty()) {
            publishMounted(key, mounted);
            if (mounted.value("mountError").toString().isEmpty())
                DiagnosticLog::instance().record("INFO", "mount", "Kindle storage opened");
        } else {
            const QString error = mountError(mountedMessage.errorName());
            reportFailure(
                key, error, "UDisks2 mount was not verified: " + mountedMessage.errorName());
        }
    }
#endif
    std::shared_ptr<MountControl> m_control;
    quint64 m_generation;
    QList<UsbKindle> m_usbDevices;
};

struct DeviceMounter::Private {
    std::shared_ptr<MountControl> control = std::make_shared<MountControl>();
    bool scanning = false;
    QVariantMap devices;
    QList<UsbKindle> usbDevices;
    bool retryPending = false;
};

DeviceMounter::DeviceMounter(bool enabled, QObject *parent)
    : QObject(parent), m_private(std::make_unique<Private>())
{
    setEnabled(enabled);
}

DeviceMounter::~DeviceMounter()
{
    const QMutexLocker lock(&m_private->control->mutex);
    m_private->control->enabled = false;
    ++m_private->control->generation;
    // An OS Mount request cannot be withdrawn. The worker owns its inputs and
    // exits after the reply; shutdown never waits on USB or authorization.
}

QVariantMap DeviceMounter::status(const QString &id, const QString &connection) const
{
    return m_private->devices.value(instanceKey(id, connection)).toMap();
}

void DeviceMounter::setEnabled(bool enabled)
{
#ifndef Q_OS_LINUX
    enabled = false;
#endif
    {
        const QMutexLocker lock(&m_private->control->mutex);
        if (m_private->control->enabled == enabled) {
            return;
        }
        m_private->control->enabled = enabled;
        ++m_private->control->generation;
    }
    if (!m_private->devices.isEmpty()) {
        m_private->devices.clear();
        emit changed();
    }
    if (enabled) {
        refresh();
    }
}

void DeviceMounter::setInventory(const QList<UsbKindle> &devices)
{
    m_private->usbDevices = devices;
    refresh();
}

void DeviceMounter::refresh(bool retryFailed)
{
    quint64 generation;
    {
        const QMutexLocker lock(&m_private->control->mutex);
        if (!m_private->control->enabled) {
            return;
        }
        generation = m_private->control->generation;
        if (retryFailed) {
            m_private->control->failures.clear();
        }
    }
    if (m_private->scanning) {
        m_private->retryPending |= retryFailed;
        return;
    }
    // Prune only when dispatching the next scan. A hold added after this
    // point remains in force throughout the scan.
    QSet<QString> present;
    for (const auto &usb : std::as_const(m_private->usbDevices)) {
        present.insert(instanceKey(usb.id, usb.connectionId));
    }
    {
        const QMutexLocker lock(&m_private->control->mutex);
        m_private->control->held.intersect(present);
        m_private->control->failures.removeIf(
            [&](QHash<QString, QString>::iterator it) { return !present.contains(it.key()); });
    }
    m_private->retryPending = false;
    auto *scan = new DeviceMountScan(m_private->control, generation, m_private->usbDevices);
    m_private->scanning = true;
    connect(
        scan,
        &DeviceMountScan::updated,
        this,
        [this, generation](const QVariantMap &records) {
            {
                const QMutexLocker lock(&m_private->control->mutex);
                if (!m_private->control->enabled || m_private->control->generation != generation) {
                    return;
                }
            }
            if (m_private->devices != records) {
                m_private->devices = records;
                emit changed();
            }
        },
        Qt::QueuedConnection);
    connect(
        scan,
        &QThread::finished,
        this,
        [this] {
            m_private->scanning = false;
            if (m_private->retryPending) {
                refresh(true);
            }
        },
        Qt::QueuedConnection);
    connect(scan, &QThread::finished, scan, &QObject::deleteLater);
    scan->start();
}

// The Linux implementation uses this instance's mount reservation state.
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
bool DeviceMounter::hold(const QString &usbId, const QString &connectionId)
{
#ifdef Q_OS_LINUX
    if (usbId.isEmpty() || connectionId.isEmpty())
        return false;
    const QString key = instanceKey(usbId, connectionId);
    const QMutexLocker lock(&m_private->control->mutex);
    m_private->control->held.insert(key);
    return m_private->control->activeMount != key;
#else
    Q_UNUSED(usbId);
    Q_UNUSED(connectionId);
    return true;
#endif
}

#include "devicemounter.moc"
