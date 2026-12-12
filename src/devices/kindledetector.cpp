#include "kindledetector.h"

#include "kindleusb.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <QThread>

#include <algorithm>
#include <memory>
#include <tuple>
#include <utility>

namespace
{
constexpr int pollIntervalMs = 2000;
constexpr char unreadableVersionStatus[] = "unreadable-version";
constexpr char invalidVersionStatus[] = "invalid-version";

bool kindleLabel(const QString &name)
{
    // Default label plus the numbered duplicate-volume names used by hosts.
    static const QRegularExpression label(QStringLiteral("^kindle(?:[ _-][0-9]+)?$"),
                                          QRegularExpression::CaseInsensitiveOption);
    return label.match(name.trimmed()).hasMatch();
}

bool userstoreFilesystem(const QByteArray &type)
{
    const QByteArray normalized = type.toLower();
    return normalized == "vfat" || normalized == "msdos" || normalized == "msdosfs" ||
           normalized == "fat" || normalized == "fat32" || normalized == "exfat";
}

QString pairingSession(const QString &canonicalRoot)
{
    // Public pairing metadata identifies the same reader when serialless USB
    // devices receive a new address after reboot. SSH still verifies its key.
    for (const auto relative : KindleStorageMetadata::pairingFiles) {
        const QFileInfo marker(QDir(canonicalRoot).filePath(relative));
        if (marker.isSymLink() || QFileInfo(marker.absolutePath()).isSymLink() ||
            !marker.isFile() || marker.size() > KindleStorageMetadata::maxPairingBytes ||
            !marker.canonicalFilePath().startsWith(canonicalRoot + '/')) {
            continue;
        }
        QFile file(marker.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const auto session =
            oxygenPairingSession(file.read(KindleStorageMetadata::maxPairingBytes + 1));
        if (!session.isEmpty()) {
            return session;
        }
    }

    return {};
}

} // namespace

bool DeviceInfo::operator==(const DeviceInfo &other) const
{
    const auto fields = [](const DeviceInfo &d) {
        return std::tie(d.id,
                        d.connection,
                        d.model,
                        d.firmware,
                        d.enteredFirmware,
                        d.session,
                        d.root,
                        d.status,
                        d.volume,
                        d.transport,
                        d.mounting,
                        d.mountError,
                        d.mountMessage,
                        d.name,
                        d.storageKey,
                        d.statusText,
                        d.fixture,
                        d.firmwareFromSettings,
                        d.metadata);
    };
    return fields(*this) == fields(other);
}

DeviceInfo KindleDetector::inspectRoot(const QString &root, const QString &name, bool fixture)
{
    const QFileInfo rootInfo(root);
    const QString canonicalRoot = rootInfo.canonicalFilePath();
    if (!rootInfo.isDir() || canonicalRoot.isEmpty()) {
        return {};
    }

    DeviceInfo device;
    device.id = (fixture ? "fixture:" : "mount:") + canonicalRoot;
    device.root = canonicalRoot;
    device.transport = StorageTransport::Filesystem;
    device.name = name.isEmpty() ? QStringLiteral("Kindle") : name;
    device.metadata["evidence"] = fixture ? "fixture-path" : "volume-label";
    device.status = "missing-version";
    device.statusText = KindleDetector::tr(
        "Firmware could not be read. Reconnect your Kindle and make its storage available over USB.");
    device.fixture = fixture;
    device.session = pairingSession(canonicalRoot);

    const QFileInfo systemInfo(QDir(canonicalRoot).filePath(QStringLiteral("system")));
    const QFileInfo versionInfo(
        QDir(canonicalRoot).filePath(QLatin1StringView(KindleStorageMetadata::versionFile)));
    // Do not follow userstore links to other host files. Files are only opened as
    // bounded, regular-file reads, including when the same parser is used by a fixture.
    if (systemInfo.isSymLink() || versionInfo.isSymLink()) {
        device.status = unreadableVersionStatus;
        return device;
    }
    if (!versionInfo.exists()) {
        return device;
    }
    device.metadata["evidence"] = KindleStorageMetadata::versionFile;
    QString rootPrefix = canonicalRoot;
    if (!rootPrefix.endsWith('/')) {
        rootPrefix += '/';
    }
    if (!versionInfo.isFile() || !versionInfo.canonicalFilePath().startsWith(rootPrefix) ||
        versionInfo.size() > KindleStorageMetadata::maxVersionBytes) {
        device.status = invalidVersionStatus;
        return device;
    }

    QFile file(versionInfo.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        device.status = unreadableVersionStatus;
        return device;
    }
    const QByteArray bytes = file.read(KindleStorageMetadata::maxVersionBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        device.status = unreadableVersionStatus;
        return device;
    }
    const QString firmware = bytes.size() <= KindleStorageMetadata::maxVersionBytes
                                 ? KindleStorageMetadata::parseFirmware(bytes)
                                 : QString();
    if (firmware.isEmpty()) {
        device.status = invalidVersionStatus;
        return device;
    }
    device.firmware = firmware;
    device.status = KindleStorageMetadata::readyStatus;
    device.statusText = KindleDetector::tr("Firmware detected from your Kindle.");
    return device;
}

namespace
{
DeviceInfo inspectVolume(const QStorageInfo &volume, const QList<UsbKindle> &usbDevices)
{
    if (!volume.isValid() || !volume.isReady() || volume.isRoot()) {
        return {};
    }
    const QString root = volume.rootPath();
    const QString usbId = usbKindleForDisk(volume.device());
    const auto usb =
        std::find_if(usbDevices.cbegin(), usbDevices.cend(), [&](const UsbKindle &candidate) {
            return !usbId.isEmpty() && candidate.id == usbId;
        });
    const bool userstore = userstoreFilesystem(volume.fileSystemType());
#ifdef Q_OS_LINUX
    // Only inspect a userstore belonging to an enumerated Kindle. A
    // removable disk label or copied version.txt is not device identity.
    if (usb == usbDevices.cend() || !userstore) {
        return {};
    }
#endif
    const bool named = kindleLabel(volume.name()) || kindleLabel(QFileInfo(root).fileName());
    // Renamed Kindles can still be identified by a FAT userstore and its
    // real firmware metadata. Never recursively search unrelated disks.
    if (!named &&
        (!userstore || !QFileInfo(QDir(root).filePath(QStringLiteral("documents"))).isDir())) {
        return {};
    }
    auto candidate = KindleDetector::inspectRoot(root, volume.name(), false);
    if (!candidate.present() ||
        (!named && candidate.status != KindleStorageMetadata::readyStatus)) {
        return {};
    }
    candidate.volume = volume.device();
    if (usb != usbDevices.cend()) {
        candidate.id = usb->id;
        candidate.model = usb->modelId;
        candidate.connection = usb->connectionId;
        candidate.metadata["modelCode"] = usb->modelCode;
        candidate.metadata["evidence"] = usb->id.startsWith("usb:") ? "usb-serial" : "usb-device";
        candidate.metadata["usbRevision"] = usb->usbRevision;
        const auto storageModel =
            usbKindleStorageModel(volume.device(), volume.fileSystemType(), *usb);
        if (!storageModel.modelId.isEmpty()) {
            candidate.model = storageModel.modelId;
            candidate.metadata["modelEvidence"] = storageModel.evidence;
            candidate.metadata["storageBytes"] = storageModel.storageBytes;
        }
    }
    return candidate;
}

QList<DeviceInfo> scanMountedDevices(const QList<UsbKindle> &usbDevices)
{
    QList<DeviceInfo> found;
    QSet<QString> visited;
    if (QThread::currentThread()->isInterruptionRequested()) {
        return {};
    }
    for (const auto &volume : QStorageInfo::mountedVolumes()) {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return {};
        }
        auto candidate = inspectVolume(volume, usbDevices);
        if (QThread::currentThread()->isInterruptionRequested()) {
            return {};
        }
        if (candidate.present() && !visited.contains(candidate.id)) {
            visited.insert(candidate.id);
            found.append(std::move(candidate));
        }
    }
    for (const auto &usb : usbDevices) {
        if (visited.contains(usb.id)) {
            continue;
        }
        DeviceInfo device;
        device.id = usb.id;
        device.name = "Kindle";
        device.connection = usb.connectionId;
        device.model = usb.modelId;
        device.status = "usb-only";
        device.metadata = {{"usbRevision", usb.usbRevision},
                           {"modelCode", usb.modelCode},
                           {"evidence", usb.id.startsWith("usb:") ? "usb-serial" : "usb-device"}};
        found.append(std::move(device));
    }
    std::sort(found.begin(), found.end(), [](const DeviceInfo &a, const DeviceInfo &b) {
        return a.id < b.id;
    });
    return found;
}
} // namespace

KindleDetector::KindleDetector(bool scanMountedVolumes, QObject *parent)
    : QObject(parent), m_scanMountedVolumes(scanMountedVolumes)
{
    m_timer.setInterval(pollIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &KindleDetector::refresh);
    m_timer.start();
    refresh();
}

KindleDetector::~KindleDetector()
{
    m_timer.stop();
    if (m_scanThread) {
        disconnect(m_scanThread, nullptr, this, nullptr);
        m_scanThread->requestInterruption();
    }
    // The worker captures only its inputs and result. It deletes itself on finish;
    // shutdown never waits for a filesystem call on an unresponsive USB device.
}

void KindleDetector::invalidateScan()
{
    ++m_generation;
    if (m_scanThread) {
        m_scanThread->requestInterruption();
    }
    if (!m_devices.isEmpty()) {
        m_devices.clear();
        emit changed();
    }
    refresh();
}

void KindleDetector::setScanMountedVolumes(bool enabled)
{
    if (m_scanMountedVolumes == enabled) {
        return;
    }
    m_scanMountedVolumes = enabled;
    invalidateScan();
}

void KindleDetector::setFixtureRoot(const QString &root)
{
    if (m_fixtureRoot == root) {
        return;
    }
    m_fixtureRoot = root;
    invalidateScan();
}

void KindleDetector::refresh()
{
    // Polls coalesce while scanning. Changed settings invalidate the result and start a new scan.
    if (m_scanThread) {
        return;
    }
    if (m_fixtureRoot.isEmpty() && !m_scanMountedVolumes) {
        return;
    }

    const auto generation = m_generation;

    struct Inventory {
        QList<UsbKindle> usb;
        QList<DeviceInfo> devices;
    };

    auto result = std::make_shared<Inventory>();
    auto *thread = QThread::create([root = m_fixtureRoot, result] {
        if (root.isEmpty()) {
            result->usb = connectedUsbKindles();
            result->devices = scanMountedDevices(result->usb);
        } else {
            const auto device = inspectRoot(root, KindleDetector::tr("Kindle fixture"), true);
            if (device.present()) {
                result->devices.append(device);
            }
        }
    });
    m_scanThread = thread;
    connect(
        thread,
        &QThread::finished,
        this,
        [this, generation, result] {
            m_scanThread = nullptr;
            if (generation != m_generation) {
                refresh();
                return;
            }
            if (result->devices != m_devices) {
                m_devices = std::move(result->devices);
                emit changed();
            }
            emit scanned(result->usb);
        },
        Qt::QueuedConnection);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}
