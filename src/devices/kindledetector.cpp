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

QString parseFirmware(const QByteArray &bytes)
{
    // Stock filesystems_setup renders /etc/prettyversion.txt into the USB-visible
    // system/version.txt, e.g. "Kindle 5.4.0 (206145 050)". The numbers in brackets
    // are build metadata, not a device code. Only the dotted firmware is extracted.
    QString content = QString::fromUtf8(bytes).trimmed();
    if (content.startsWith(QChar::ByteOrderMark)) {
        content.remove(0, 1);
    }
    static const QRegularExpression version(QStringLiteral(
        "\\AKindle[ \\t]+([0-9]{1,2}(?:\\.[0-9]{1,2}){1,5})(?:[ \\t]+\\([^\\r\\n()]*\\))?\\z"));
    const auto match = version.match(content);
    return match.hasMatch() ? match.captured(1) : QString();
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

QVariantMap KindleDetector::inspectRoot(const QString &root, const QString &name, bool fixture)
{
    const QFileInfo rootInfo(root);
    if (!rootInfo.isDir()) {
        return {};
    }
    const QString canonicalRoot = rootInfo.canonicalFilePath();
    if (canonicalRoot.isEmpty()) {
        return {};
    }

    QVariantMap device{
        {"id", (fixture ? QStringLiteral("fixture:") : QStringLiteral("mount:")) + canonicalRoot},
        {"path", canonicalRoot},
        {"name", name.isEmpty() ? QStringLiteral("Kindle") : name},
        {"firmware", QString()},
        {"modelId", QString()},
        {"evidence", fixture ? QStringLiteral("fixture-path") : QStringLiteral("volume-label")},
        {"status", QStringLiteral("missing-version")},
        {"statusText",
         KindleDetector::tr("Firmware could not be read. Reconnect your Kindle and make its "
                            "storage available over USB.")},
        {"fixture", fixture}};

    const auto session = pairingSession(canonicalRoot);
    if (!session.isEmpty()) {
        device["oxygenSession"] = session;
    }

    const QFileInfo systemInfo(QDir(canonicalRoot).filePath(QStringLiteral("system")));
    const QFileInfo versionInfo(
        QDir(canonicalRoot).filePath(QLatin1StringView(KindleStorageMetadata::versionFile)));
    // Do not follow userstore links to other host files. Files are only opened as
    // bounded, regular-file reads, including when the same parser is used by a fixture.
    if (systemInfo.isSymLink() || versionInfo.isSymLink()) {
        device["status"] = unreadableVersionStatus;
        return device;
    }
    if (!versionInfo.exists()) {
        return device;
    }
    device["evidence"] = KindleStorageMetadata::versionFile;
    QString rootPrefix = canonicalRoot;
    if (!rootPrefix.endsWith('/')) {
        rootPrefix += '/';
    }
    if (!versionInfo.isFile() || !versionInfo.canonicalFilePath().startsWith(rootPrefix) ||
        versionInfo.size() > KindleStorageMetadata::maxVersionBytes) {
        device["status"] = invalidVersionStatus;
        return device;
    }

    QFile file(versionInfo.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        device["status"] = unreadableVersionStatus;
        return device;
    }
    const QByteArray bytes = file.read(KindleStorageMetadata::maxVersionBytes + 1);
    if (file.error() != QFileDevice::NoError) {
        device["status"] = unreadableVersionStatus;
        return device;
    }
    const QString firmware =
        bytes.size() <= KindleStorageMetadata::maxVersionBytes ? parseFirmware(bytes) : QString();
    if (firmware.isEmpty()) {
        device["status"] = invalidVersionStatus;
        return device;
    }
    device["firmware"] = firmware;
    device["status"] = KindleStorageMetadata::readyStatus;
    device["statusText"] = KindleDetector::tr("Firmware detected from your Kindle.");
    return device;
}

namespace
{
QVariantMap inspectVolume(const QStorageInfo &volume, const QList<UsbKindle> &usbDevices)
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
    if (candidate.isEmpty() ||
        (!named && candidate.value("status").toString() != KindleStorageMetadata::readyStatus)) {
        return {};
    }
    candidate["storageDevice"] = QString::fromLocal8Bit(volume.device());
    if (usb != usbDevices.cend()) {
        candidate["id"] = usb->id;
        candidate["modelId"] = usb->modelId;
        candidate["modelCode"] = usb->modelCode;
        candidate["evidence"] = usb->id.startsWith("usb:") ? "usb-serial" : "usb-device";
        candidate["connectionId"] = usb->connectionId;
        candidate["usbRevision"] = usb->usbRevision;
        const auto storageModel =
            usbKindleStorageModel(volume.device(), volume.fileSystemType(), *usb);
        if (!storageModel.modelId.isEmpty()) {
            candidate["modelId"] = storageModel.modelId;
            candidate["modelEvidence"] = storageModel.evidence;
            candidate["storageBytes"] = storageModel.storageBytes;
        }
    }
    return candidate;
}

QVariantList scanMountedDevices(const QList<UsbKindle> &usbDevices)
{
    QVariantList found;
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
        if (candidate.isEmpty()) {
            continue;
        }
        const QString id = candidate.value("id").toString();
        if (visited.contains(id)) {
            continue;
        }
        visited.insert(id);
        found.append(candidate);
    }
    for (const auto &usb : usbDevices) {
        if (visited.contains(usb.id)) {
            continue;
        }
        found.append(
            QVariantMap{{"id", usb.id},
                        {"name", "Kindle"},
                        {"connectionId", usb.connectionId},
                        {"usbRevision", usb.usbRevision},
                        {"modelId", usb.modelId},
                        {"modelCode", usb.modelCode},
                        {"path", ""},
                        {"firmware", ""},
                        {"evidence", usb.id.startsWith("usb:") ? "usb-serial" : "usb-device"},
                        {"status", "usb-only"}});
    }
    std::sort(found.begin(), found.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("id").toString() < b.toMap().value("id").toString();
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

QVariantList KindleDetector::devices() const
{
    return m_devices;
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
        QVariantList devices;
    };

    auto result = std::make_shared<Inventory>();
    auto *thread = QThread::create([root = m_fixtureRoot, result] {
        if (root.isEmpty()) {
            result->usb = connectedUsbKindles();
            result->devices = scanMountedDevices(result->usb);
        } else {
            const auto device = inspectRoot(root, KindleDetector::tr("Kindle fixture"), true);
            if (!device.isEmpty()) {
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
