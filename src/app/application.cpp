#include "application.h"

#include "catalog/unlockcatalog.h"
#include "devices/kindleusb.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QMetaEnum>
#include <QSignalBlocker>

namespace
{
QString surfaceKey(Surface::Id surface)
{
    return QString::fromLatin1(QMetaEnum::fromType<Surface::Id>().valueToKey(surface));
}

QString translated(const char *text)
{
    return QCoreApplication::translate("AppView", text);
}
} // namespace

Application::Application(bool simulated, Preferences &preferences, QObject *parent)
    : QObject(parent), m_simulated(simulated), m_preferences(preferences), m_devices(!simulated)
{
    createController();
    connect(&m_deviceCatalogs, &CatalogData::changed, this, &Application::changed);
    connect(&m_deviceCatalogs, &CatalogData::ready, this, [this] {
        m_devices.refresh();
        emit m_devices.changed();
        m_controller->catalogsReady();
        emit catalogsReady();
    });
    connect(&m_devices, &DeviceSession::changed, this, &Application::changed);
    connect(&m_preferences, &Preferences::changed, this, &Application::changed);
    connect(this, &Application::surfaceChanged, this, &Application::changed);
}

Application::~Application()
{
    m_controller->blockSignals(true);
}

void Application::createController()
{
    m_controller = std::make_unique<OperationController>(
        m_preferences, m_devices, m_catalog, physical(), this);
    connect(m_controller.get(), &OperationController::changed, this, &Application::changed);
    connect(jobs(), &DeviceJobs::pairedDevicesChanged, this, [this] {
        if (!m_pairedDeviceId.isEmpty() && pairedDevice().isEmpty()) {
            m_pairedDeviceId.clear();
            if (m_surfaces.removeAll(Surface::PairedDevice)) {
                emit surfaceChanged();
            }
        }
        emit pairedDeviceChanged();
    });
}

QString Application::surfaceId() const
{
    return surfaceKey(surface()).toLower();
}

QString Application::surfacePage() const
{
    if (surface() == Surface::Developer) {
        return QStringLiteral("DeveloperPanel.qml");
    }
    if (surface() == Surface::PairedDevice) {
        return QStringLiteral("DevicePage.qml");
    }
    const auto page = surface() == Surface::Details ? Surface::Wizard : surface();
    return surfaceKey(page) + QStringLiteral("Page.qml");
}

QVariantMap Application::pairedDevice() const
{
    const auto &devices = jobs()->pairedDevices();
    for (const auto &entry : devices) {
        const auto device = entry.toMap();
        if (device.value("id").toString() == m_pairedDeviceId) {
            return device;
        }
    }
    return {};
}

void Application::showPairedDevice(const QString &id)
{
    m_pairedDeviceId = id;
    setSurface(Surface::PairedDevice);
    emit pairedDeviceChanged();
}

void Application::openSurface(const QString &id)
{
    const auto surfaces = QMetaEnum::fromType<Surface::Id>();
    for (int index = 0; index < surfaces.keyCount(); ++index) {
        const auto surface = static_cast<Surface::Id>(surfaces.value(index));
        if (surfaceKey(surface).toLower() == id) {
            setSurface(surface);
            return;
        }
    }
}

Surface::Id Application::sidebarSection() const
{
    if (m_surfaces.contains(Surface::Shell)) {
        return Surface::Shell;
    }
    if (m_surfaces.contains(Surface::Settings)) {
        return Surface::Settings;
    }
    return m_surfaces.contains(Surface::Devices) ? Surface::Devices : Surface::Home;
}

void Application::setSurface(Surface::Id destination)
{
    if (destination == Surface::Wifi) {
        const auto agent = jobs()->agentStatus();
        const auto saved = pairedDevice();
        const bool selected = surface() == Surface::Device ||
                              (surface() == Surface::PairedDevice &&
                               (saved.value("session").toString() == agent.session ||
                                saved.value("id").toString() == agent.deviceIdentity));
        if (!selected || !agent.connected || !agent.verified || agent.session.isEmpty())
            return;
        m_wifiPeer = agent.session;
    }
    if (destination == Surface::PairedDevice && pairedDevice().isEmpty()) {
        destination = Surface::Devices;
    }
    if (destination == surface()) {
        return;
    }
    const bool keepOrigin = destination == Surface::Logs || destination == Surface::Credits ||
                            destination == Surface::Developer || destination == Surface::Device ||
                            destination == Surface::Wifi ||
                            (destination == Surface::Filler && surface() == Surface::Wizard);
    if (destination == Surface::PairedDevice) {
        m_surfaces = {Surface::Home, Surface::Devices};
    } else if (!keepOrigin) {
        m_surfaces = {Surface::Home};
    }
    if (destination != Surface::Home) {
        m_surfaces.append(destination);
    }
    emit surfaceChanged();
}

void Application::goBack()
{
    if (backSurface() == Surface::Home) {
        setSurface(Surface::Home);
        return;
    }
    m_surfaces.removeLast();
    emit surfaceChanged();
}

bool Application::settingsLocked() const
{
    return m_controller->status().started() || jobs()->agentStatus().setupComplete;
}

void Application::setSkipFiller(bool skip)
{
    if (settingsLocked()) {
        return;
    }
    m_preferences.setSkipFiller(skip);
}

bool Application::setBundleUrl(const QString &address)
{
    return !settingsLocked() && m_preferences.setBundleUrl(address);
}

void Application::setSelectedMethod(const QString &id)
{
    if (!settingsLocked()) {
        selection()->setSelectedMethod(id);
    }
}

bool Application::startUnlock()
{
    if (m_controller->status().started()) {
        setSurface(m_controller->status().running() ? Surface::Wizard : Surface::Home);
        return true;
    }
    const bool started = m_controller->start();
    if (started) {
        setSurface(Surface::Wizard);
    }
    return started;
}

void Application::setDevice(const QString &model, const QString &firmware)
{
    if (settingsLocked()) {
        return;
    }
    const auto &device = m_devices.current();
    if (m_devices.firmwareEntryAllowed() && model == device.model) {
        m_devices.confirmFirmware(firmware);
        return;
    }
    if (physical() && device.present()) {
        return;
    }
    selection()->setDevice(model, firmware);
    if (!physical()) {
        setMockStorage(!model.isEmpty());
    }
}

void Application::setDeveloperMode(bool enabled)
{
    if (m_developer == enabled) {
        return;
    }
    {
        const QSignalBlocker deviceSignals(&m_devices);
        m_controller->blockSignals(true);
        m_controller.reset();
        m_developer = enabled;
        m_devices.setPhysical(physical());
        m_preferences.setPersistent(physical());
        createController();
    }
    if (enabled) {
        selection()->setDevice("KV", "5.13.6");
        setMockConnected(true);
    }
    m_pairedDeviceId.clear();
    if (m_surfaces.removeAll(Surface::PairedDevice)) {
        emit surfaceChanged();
    }
    emit modeChanged();
    emit pairedDeviceChanged();
    emit m_devices.changed();
}

void Application::setMockConnected(bool connected)
{
    if (physical()) {
        return;
    }
    setMockStorage(connected);
    jobs()->setConnected(connected);
}

void Application::setMockStorage(bool connected)
{
    auto device = m_devices.current();
    if (connected) {
        device.id = "simulator";
        device.model = selection()->modelId();
        device.firmware = selection()->firmware();
        device.transport = StorageTransport::Filesystem;
        device.volume = "simulator";
        device.status = "ready";
        if (device.root.isEmpty()) {
            device.root = "/simulator/userstore";
        }
    } else {
        device = {};
    }
    m_devices.setFixtureDevice(device);
}

bool Application::setPreviewMethod(const QString &method)
{
    if (physical()) {
        return false;
    }
    if (method.isEmpty()) {
        m_controller->reset();
        selection()->setSelectedMethod({});
        return true;
    }
    for (const auto &entry : UnlockCatalog::methods()) {
        const auto candidate = entry.toObject();
        if (candidate.value("id").toString() != method ||
            !candidate.value("enabled").toBool(true)) {
            continue;
        }
        const auto preview = candidate.value("preview").toObject();
        m_controller->reset();
        selection()->setDevice(preview.value("model").toString(),
                               preview.value("firmware").toString());
        selection()->setSelectedMethod(method);
        setMockConnected(m_devices.current().present());
        return selection()->selectedMethod() == method;
    }
    return false;
}

QVariantList Application::previewMethods()
{
    QVariantList result{QVariantMap{{"id", ""}, {"name", tr("Automatic")}}};
    for (const auto &entry : UnlockCatalog::methods()) {
        const auto method = entry.toObject();
        if (method.value("enabled").toBool(true)) {
            result.append(QVariantMap{{"id", method.value("id").toString()},
                                      {"name", method.value("name").toString()}});
        }
    }
    return result;
}

bool Application::retainedDevice() const
{
    return selection()->modelIdentified() &&
           (m_controller->status().started() || jobs()->agentStatus().paired) &&
           (m_devices.identityPending() || !m_devices.current().present());
}

bool Application::deviceConnected() const
{
    return m_devices.current().present() || jobs()->agentStatus().connected;
}

QString Application::connectedDeviceName() const
{
    const auto &agent = jobs()->agentStatus();
    QString model = agent.connected ? agent.model : m_devices.current().model;
    if (!agent.connected && !m_devices.current().present()) {
        const auto inventory = m_devices.devices();
        if (inventory.size() == 1) {
            model = inventory.constFirst().toMap().value("modelId").toString();
        }
    }
    const auto name = model == "UNKNOWN" ? QString() : kindleModelLabel(model);
    return name.isEmpty() ? QString()
                          : QCoreApplication::translate("Workflow", name.toUtf8().constData());
}

bool Application::firmwareEntryAllowed() const
{
    return m_controller->status().atDeviceStage() && m_devices.firmwareEntryAllowed();
}

bool Application::setupUnavailableForModel() const
{
    const auto &device = m_devices.current();
    return CatalogData::available() && device.identified() &&
           !UnlockCatalog::supportsModel(device.model);
}

QString Application::compatibilityDetail() const
{
    if (!CatalogData::available()) {
        return m_deviceCatalogs.error().isEmpty() ? tr("Loading device compatibility…")
                                                  : m_deviceCatalogs.error();
    }
    if (setupUnavailableForModel()) {
        return translated("Setup is unavailable for this Kindle model.");
    }
    const auto &device = m_devices.current();
    if (!device.enteredFirmware.isEmpty()) {
        const auto route = UnlockCatalog::select({device.model, device.enteredFirmware, {}});
        if (route.value("tooling") != "opkg") {
            return translated("Setup is unavailable for this firmware version.");
        }
        return translated("This version is supported. Automatic setup requires Oxygen to read the "
                          "firmware from the Kindle.");
    }
    if (firmwareEntryAllowed() && selection()->firmware().isEmpty()) {
        return translated("Select the version at the bottom of Kindle Settings.");
    }
    if (m_developer || !m_devices.current().present()) {
        return selection()->compatibilityDetail();
    }
    if (!selection()->modelIdentified()) {
        return translated("Oxygen cannot identify this Kindle’s exact model yet, so unlock "
                          "availability cannot be checked.");
    }
    if (selection()->firmware().isEmpty()) {
        if (device.transport == StorageTransport::Mtp && device.storageReady()) {
            return device.attributes.value("statusText").toString();
        }
        return translated("Make your Kindle’s storage available over USB so Oxygen can read its "
                          "firmware.");
    }
    return selection()->compatibilityDetail();
}

QString Application::connectionChannel() const
{
    if (jobs()->agentStatus().connected) {
        return translated("SSH over USB");
    }
    const auto device = m_devices.current();
    if (device.transport == StorageTransport::Mtp) {
        return translated("MTP");
    }
    if (!device.root.isEmpty()) {
        return translated("File storage");
    }
    return device.present() ? translated("USB · waiting for storage") : QString();
}
