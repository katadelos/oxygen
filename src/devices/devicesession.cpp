#include "devicesession.h"

#include "catalog/unlockcatalog.h"
#include "support/diagnosticlog.h"

#include <utility>

DeviceInfo DeviceInfo::fromVariant(const QVariantMap &value)
{
    DeviceInfo info;
    info.attributes = value;
    info.id = value.value("id").toString();
    info.connection = value.value("connectionId").toString();
    info.model = value.value("modelId").toString();
    info.firmware = value.value("firmware").toString();
    info.enteredFirmware = value.value("enteredFirmware").toString();
    info.session = value.value("oxygenSession").toString();
    info.root = value.value("path").toString();
    info.volume = value.value("storageDevice").toString().toLocal8Bit();
    info.status = value.value("status").toString();
    if (value.value("transport") == MtpStorage::transportName) {
        info.transport = StorageTransport::Mtp;
    } else if (!info.root.isEmpty()) {
        info.transport = StorageTransport::Filesystem;
    }

    info.mounting = value.value("mountBusy").toBool();
    info.mountError = value.value("mountError").toString();
    info.mountMessage = value.value("mountMessage").toString();
    return info;
}

bool DeviceInfo::storageReady() const
{
    return identified() &&
           (transport == StorageTransport::Mtp ? status == KindleStorageMetadata::readyStatus
                                               : transport == StorageTransport::Filesystem &&
                                                     !root.isEmpty() && !volume.isEmpty());
}

StorageBinding DeviceInfo::storageBinding() const
{
    return {id, attributes.value("storageKey").toString(), root, volume};
}

bool DeviceInfo::sameStorage(const DeviceInfo &other) const
{
    return id == other.id && connection == other.connection && transport == other.transport &&
           root == other.root && volume == other.volume &&
           attributes.value("storageKey") == other.attributes.value("storageKey") &&
           storageReady() == other.storageReady();
}

DeviceSession::DeviceSession(bool physical, QObject *parent)
    : QObject(parent), m_detector(physical, this), m_mounter(physical, this), m_mtp(physical, this),
      m_physical(physical)
{
    m_updateTimer.setSingleShot(true);
    connect(&m_updateTimer, &QTimer::timeout, this, &DeviceSession::update);
    connect(&m_detector, &KindleDetector::changed, this, &DeviceSession::scheduleRefresh);
    connect(&m_detector, &KindleDetector::scanned, &m_mounter, &DeviceMounter::setInventory);
    connect(&m_detector, &KindleDetector::scanned, &m_mtp, &MtpStorage::setInventory);
    connect(&m_mounter, &DeviceMounter::changed, this, &DeviceSession::scheduleRefresh);
    connect(&m_mtp, &MtpStorage::changed, this, &DeviceSession::scheduleRefresh);
    scheduleRefresh();
}

void DeviceSession::setPhysical(bool enabled)
{
    if (m_physical == enabled) {
        return;
    }
    m_physical = enabled;
    m_fixtureDevices.reset();
    m_mtp.setEnabled(enabled);
    m_mounter.setEnabled(enabled);
    m_detector.setScanMountedVolumes(enabled);
    m_selected.clear();
    m_confirmedFirmware = {};
    m_enteredMtpFirmware.clear();
    setCurrent({});
    m_boundIdentity.clear();
    m_boundSession.clear();
    m_locked = false;
    m_transport = StorageTransport::None;
    m_mtp.setDevice({});
    scheduleRefresh();
}

void DeviceSession::setFixtureRoot(const QString &path)
{
    m_fixtureDevices.reset();
    m_detector.setFixtureRoot(path);
    scheduleRefresh();
}

void DeviceSession::setFixtureDevice(const DeviceInfo &device)
{
    if (m_physical) {
        return;
    }
    m_fixtureDevices.emplace();
    if (device.present()) {
        auto fields = device.attributes;
        fields.remove("enteredFirmware");
        fields.insert("id", device.id);
        fields.insert("connectionId", device.connection);
        fields.insert("modelId", device.model);
        fields.insert("firmware", device.firmware);
        fields.insert("oxygenSession", device.session);
        fields.insert("path", device.root);
        fields.insert("storageDevice", QString::fromLocal8Bit(device.volume));
        fields.insert("status", device.status);
        fields.insert("transport",
                      device.transport == StorageTransport::Mtp ? MtpStorage::transportName
                                                                : "usb");
        fields.insert("fixture", true);
        fields.insert("mountBusy", device.mounting);
        fields.insert("mountError", device.mountError);
        fields.insert("mountMessage", device.mountMessage);
        m_fixtureDevices->append(fields);
    }
    update();
}

void DeviceSession::scheduleRefresh()
{
    if (!m_updateTimer.isActive()) {
        m_updateTimer.start(0);
    }
}

void DeviceSession::refresh(bool retryMount)
{
    if (retryMount) {
        m_mounter.refresh(true);
        m_mtp.refresh(true);
    }
    m_detector.refresh(); // The completed USB scan feeds both storage backends.
}

bool DeviceSession::matchesBinding(const DeviceInfo &device) const
{
    return (!m_boundSession.isEmpty() && device.session == m_boundSession) ||
           (!m_boundIdentity.isEmpty() && device.id == m_boundIdentity);
}

void DeviceSession::bind(const QString &identity, const QString &session, bool locked)
{
    m_boundIdentity = identity;
    m_boundSession = session;
    if (m_locked && !locked) {
        // A replacement may already be in the inventory, waiting for this lock.
        scheduleRefresh();
    }
    m_locked = locked;
    // An authenticated Gold connection can establish ownership before USB
    // storage returns. A previously selected reader must not keep that role.
    if (locked && m_current.present() && !matchesBinding(m_current) &&
        (!identity.isEmpty() || !session.isEmpty())) {
        m_selected.clear();
        setCurrent({});
        m_mtp.setDevice({});
        scheduleRefresh();
        emit changed();
    }
}

bool DeviceSession::select(const QString &id)
{
    for (const auto &entry : std::as_const(m_devices)) {
        const auto fields = entry.toMap();
        if (fields.value("id") == id) {
            const bool changedDevice = fields != m_current.attributes;
            if (!applySelection(DeviceInfo::fromVariant(fields))) {
                return false;
            }
            if (changedDevice) {
                emit changed();
            }
            return true;
        }
    }
    return false;
}

bool DeviceSession::applySelection(const DeviceInfo &device)
{
    const bool same = device.id == m_selected || matchesBinding(device);
    if (m_locked && !same &&
        (!m_selected.isEmpty() || !m_boundIdentity.isEmpty() || !m_boundSession.isEmpty())) {
        return false;
    }
    if (!same) {
        m_mtp.cancel();
    }
    m_selected = device.id;
    if (!same || device.transport != StorageTransport::None) {
        m_transport = device.transport;
    }
    // The USB selection is known before discovery determines its transport.
    m_mtp.setDevice(device.transport == StorageTransport::Filesystem ? QString() : device.id);
    if (m_current.attributes != device.attributes) {
        setCurrent(device);
        emit selected(device);
    }
    return true;
}

void DeviceSession::setCurrent(const DeviceInfo &device)
{
    const bool changedStorage = !m_current.sameStorage(device);
    m_current = device;
    if (changedStorage) {
        emit storageChanged();
    }
}

void DeviceSession::applyConfirmedFirmware(QVariantList &devices)
{
    if (m_confirmedFirmware.id.isEmpty()) {
        return;
    }
    for (auto &entry : devices) {
        auto fields = entry.toMap();
        if (fields.value("id") != m_confirmedFirmware.id) {
            continue;
        }
        const auto model = fields.value("modelId").toString();
        if (!fields.value("firmware").toString().isEmpty() ||
            (!model.isEmpty() && model != m_confirmedFirmware.model)) {
            m_confirmedFirmware = {};
            return;
        }
        if (fields.value("path").toString().isEmpty()) {
            return;
        }
        if (model == m_confirmedFirmware.model && fields.value("status") == "missing-version") {
            fields.insert("firmware", m_confirmedFirmware.version);
            fields.insert("firmwareFromSettings", true);
            entry = fields;
        } else {
            m_confirmedFirmware = {};
        }
        return;
    }
    // Only a serial-derived identity identifies the same reader after disconnection.
    if (!m_confirmedFirmware.id.startsWith("usb:")) {
        m_confirmedFirmware = {};
    }
}

void DeviceSession::applyEnteredMtpFirmware(QVariantList &devices)
{
    if (m_enteredMtpFirmware.isEmpty()) {
        return;
    }
    // Keep Device Info entries for this attachment. A reported version
    // supersedes the entry, even if the MTP metadata later disappears.
    const auto previous = std::exchange(m_enteredMtpFirmware, {});
    for (auto &entry : devices) {
        auto fields = entry.toMap();
        const auto recorded = previous.constFind(fields.value("id").toString());
        if (recorded == previous.cend() || fields.value("connectionId") != recorded->connection ||
            fields.value("modelId") != recorded->model ||
            !fields.value("firmware").toString().isEmpty()) {
            continue;
        }
        m_enteredMtpFirmware.insert(recorded.key(), *recorded);
        if (fields.value("transport") == MtpStorage::transportName) {
            fields.insert("enteredFirmware", recorded->version);
            entry = fields;
        }
    }
}

void DeviceSession::update()
{
    auto devices = m_fixtureDevices ? *m_fixtureDevices : m_detector.devices();
    if (m_physical) {
        for (auto &entry : devices) {
            auto device = entry.toMap();
            const auto id = device.value("id").toString();
            const auto connection = device.value("connectionId").toString();
            if (device.value("path").toString().isEmpty()) {
                device.insert(m_mtp.status(id, connection));
            }
            device.insert(m_mounter.status(id, connection));
            entry = device;
        }
    }
    applyConfirmedFirmware(devices);
    applyEnteredMtpFirmware(devices);
    const bool different = devices != m_devices;
    m_devices = devices;
    const auto before = m_selected;
    updateSelection();
    if (different || before != m_selected) {
        const auto device = current();
        DiagnosticLog::instance().record(
            "INFO",
            "device",
            device.present() ? QString("model=%1 firmware=%2 status=%3")
                                   .arg(device.model, device.firmware, device.status)
                             : "Disconnected");
        emit changed();
    }
}

void DeviceSession::updateSelection()
{
    DeviceInfo candidate;
    for (const auto &entry : std::as_const(m_devices)) {
        const auto device = DeviceInfo::fromVariant(entry.toMap());
        if (device.id == m_selected) {
            candidate = device;
            break;
        }
        if (!candidate.present() && (matchesBinding(device) || m_devices.size() == 1)) {
            candidate = device;
        }
    }
    if (!candidate.present() || !applySelection(candidate)) {
        setCurrent({});
    }
}

bool DeviceSession::identityPending() const
{
    const auto &device = m_current;
    if (!m_physical && device.attributes.value("fixture").toBool()) {
        return false;
    }
    if (device.present()) {
        return !device.identified();
    }
    if (m_locked) {
        for (const auto &entry : m_devices) {
            if (!DeviceInfo::fromVariant(entry.toMap()).identified()) {
                return true;
            }
        }
    }
    return false;
}

bool DeviceSession::firmwareEntryAllowed() const
{
    const auto &device = m_current;
    return (device.model == "K4" || device.model == "K4B") && !device.root.isEmpty() &&
           device.status == "missing-version" &&
           (device.firmware.isEmpty() || device.attributes.value("firmwareFromSettings").toBool());
}

QStringList DeviceSession::firmwareVersions(const QString &model)
{
    if (model != "K4" && model != "K4B") {
        return {};
    }
    QStringList versions{"4.1.4", "4.1.3", "4.1.2", "4.1.1", "4.1.0"};
    if (model == "K4") {
        versions.append({"4.0.1", "4.0"});
    }
    return versions;
}

void DeviceSession::confirmFirmware(const QString &version)
{
    if (firmwareEntryAllowed() && firmwareVersions(m_current.model).contains(version)) {
        m_confirmedFirmware = {m_current.id, m_current.model, version};
        update();
    }
}

bool DeviceSession::mtpFirmwareEntryAllowed() const
{
    return m_current.transport == StorageTransport::Mtp && m_current.storageReady() &&
           !m_current.connection.isEmpty() && m_current.firmware.isEmpty() &&
           !UnlockCatalog::minimumMtpFirmware(m_current.model).isEmpty() &&
           UnlockCatalog::supportsModel(m_current.model);
}

QString DeviceSession::mtpFirmwareError(const QString &version) const
{
    return UnlockCatalog::mtpFirmwareError(m_current.model, version.trimmed());
}

bool DeviceSession::confirmMtpFirmware(const QString &version)
{
    const auto cleaned = version.trimmed();
    if (!mtpFirmwareEntryAllowed() || !mtpFirmwareError(cleaned).isEmpty()) {
        return false;
    }
    m_enteredMtpFirmware.insert(m_current.id, {m_current.connection, m_current.model, cleaned});
    update();
    return true;
}

bool DeviceSession::pairedStorage(const QString &session, const QString &identity) const
{
    const auto &device = m_current;
    return !session.isEmpty() && device.storageReady() &&
           (device.session == session || (device.id.startsWith("usb:") && device.id == identity));
}

bool DeviceSession::holdMount(const DeviceInfo &expected)
{
    return m_current.sameStorage(expected) && m_mounter.hold(expected.id, expected.connection);
}
