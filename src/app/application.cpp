#include "application.h"

#include "catalog/unlockcatalog.h"
#include "devices/kindleusb.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QMetaEnum>
#include <QSignalBlocker>

#include <algorithm>

namespace
{
QString surfaceKey(Surface::Id surface)
{
    return QString::fromLatin1(QMetaEnum::fromType<Surface::Id>().valueToKey(surface));
}

int sectionIndex(Surface::Id section)
{
    static const QList<Surface::Id> sections{
        Surface::Home, Surface::Devices, Surface::Shell, Surface::Settings};
    return sections.indexOf(section);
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
    connect(&m_devices, &DeviceSession::changed, this, &Application::refreshDevices);
    connect(&m_preferences, &Preferences::languageChanged, this, &Application::refreshDevices);
    connect(this, &Application::modeChanged, this, &Application::refreshDevices);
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
    connect(jobs(), &DeviceJobs::agentChanged, this, &Application::refreshDevices);
    connect(jobs(), &DeviceJobs::pairedDevicesChanged, this, [this] {
        refreshDevices();
        if (!m_pairedDeviceId.isEmpty() && savedDevice().pairingId().isEmpty()) {
            clearSavedDevice();
        }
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

void Application::refreshDevices()
{
    m_entries = DeviceEntries::collect(m_devices.devices(),
                                       m_devices.current().id,
                                       m_devices.observed(),
                                       jobs()->pairedDevices(),
                                       jobs()->agentStatus());
    emit devicesChanged();
    emit pairedDeviceChanged();
}

DeviceEntry Application::savedDevice() const
{
    for (const auto &entry : m_entries.rows) {
        if (!entry.pairingId().isEmpty() && entry.pairingId() == m_pairedDeviceId) {
            return entry;
        }
    }
    return {};
}

bool Application::hasPairedSetup() const
{
    return m_devices.current().present() ? currentDevice().setupComplete : m_entries.hasSetup;
}

QVariantList Application::readerChoices() const
{
    QVariantList choices;
    for (const auto &reader : m_devices.devices()) {
        choices.append(
            QVariantMap{{"id", reader.id}, {"label", DeviceEntries::readerName(reader)}});
    }
    return choices;
}

bool Application::anyDeviceConnected() const
{
    return m_devices.count() > 0 || jobs()->agentStatus().connected;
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
        const bool selected = surface() == Surface::Device ||
                              (surface() == Surface::PairedDevice && savedDevice().managed);
        if (!selected || !agent.connected || !agent.verified || agent.session.isEmpty())
            return;
        m_wifiPeer = agent.session;
    }
    if (destination == Surface::PairedDevice && savedDevice().pairingId().isEmpty()) {
        destination = Surface::Devices;
    }
    if (destination == surface()) {
        return;
    }
    const bool keepOrigin = destination == Surface::Logs || destination == Surface::Credits ||
                            destination == Surface::Developer || destination == Surface::Device ||
                            destination == Surface::Wifi ||
                            (destination == Surface::Filler && surface() == Surface::Wizard);
    QList<Surface::Id> route = keepOrigin ? m_surfaces : QList<Surface::Id>{Surface::Home};
    if (destination == Surface::PairedDevice) {
        route.append(Surface::Devices);
    }
    if (destination != Surface::Home) {
        route.append(destination);
    }
    setRoute(std::move(route));
}

void Application::setRoute(QList<Surface::Id> route)
{
    const auto previous = sidebarSection();
    const bool back = route.size() < m_surfaces.size();
    m_surfaces = std::move(route);
    const auto section = sidebarSection();
    if (previous == section) {
        m_motion = back ? Surface::Pop : Surface::Push;
    } else {
        m_motion = sectionIndex(section) < sectionIndex(previous) ? Surface::SectionUp
                                                                  : Surface::SectionDown;
    }
    emit surfaceChanged();
}

void Application::goBack()
{
    if (m_surfaces.size() > 1) {
        setRoute(m_surfaces.sliced(0, m_surfaces.size() - 1));
    }
}

void Application::clearSavedDevice()
{
    m_pairedDeviceId.clear();
    auto route = m_surfaces;
    if (route.removeAll(Surface::PairedDevice)) {
        setRoute(std::move(route));
    }
    emit pairedDeviceChanged();
}

DeviceReadiness Application::readiness() const
{
    const auto &reader = m_devices.current();
    const auto agent = jobs()->agentStatus();
    const auto *selected = selection();
    const bool present = deviceConnected() || retainedDevice();

    DeviceReadiness state;
    state.managing = agent.setupComplete && !m_controller->status().running();
    state.hasModel = present && selected->modelIdentified();
    state.hasFirmware = present && !selected->firmware().isEmpty();
    state.waiting = m_devices.identityPending() && !agent.connected;
    if (!settingsLocked()) {
        state.setupUnavailable = setupUnavailableForModel();
        if (!reader.mounting && reader.mountError.isEmpty()) {
            state.chooseFirmware = firmwareEntryAllowed();
            state.enterFirmware = m_devices.mtpFirmwareEntryAllowed();
        }
    }
    if (CatalogData::available() && !state.managing && deviceConnected() && state.hasFirmware) {
        state.invalid = !selected->firmwareValid() ||
                        (state.hasModel && (!selected->compatible() || !selected->nativeSetup()));
    }
    return state;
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
    clearSavedDevice();
    emit modeChanged();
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
        return QCoreApplication::translate("AppView",
                                           "Setup is unavailable for this Kindle model.");
    }
    const auto &device = m_devices.current();
    if (!device.enteredFirmware.isEmpty()) {
        const auto route =
            UnlockCatalog::matchingMethods(device.model, device.enteredFirmware).preferred;
        if (route.tooling != "opkg") {
            return QCoreApplication::translate("AppView",
                                               "Setup is unavailable for this firmware version.");
        }
        return QCoreApplication::translate(
            "AppView",
            "This version is supported. Automatic setup requires Oxygen to read the "
            "firmware from the Kindle.");
    }
    if (firmwareEntryAllowed() && selection()->firmware().isEmpty()) {
        return QCoreApplication::translate("AppView",
                                           "Select the version at the bottom of Kindle Settings.");
    }
    if (m_developer || !m_devices.current().present()) {
        return selection()->compatibilityDetail();
    }
    if (!selection()->modelIdentified()) {
        return QCoreApplication::translate(
            "AppView",
            "Oxygen cannot identify this Kindle’s exact model yet, so unlock "
            "availability cannot be checked.");
    }
    if (selection()->firmware().isEmpty()) {
        if (device.transport == StorageTransport::Mtp && device.storageReady()) {
            return device.statusText;
        }
        return QCoreApplication::translate(
            "AppView",
            "Make your Kindle’s storage available over USB so Oxygen can read its "
            "firmware.");
    }
    return selection()->compatibilityDetail();
}
