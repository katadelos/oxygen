#include "app/application.h"
#include "devices/kindleusb.h"
#include "gold/goldfiles.h"
#include "simulator.h"
#include "support/diagnosticlog.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QMetaEnum>
#include <QMetaProperty>
#include <QTimer>
#include <QUuid>

#include <algorithm>

namespace
{
QJsonValue jsonValue(const QVariant &value)
{
    if (value.metaType().flags().testFlag(QMetaType::IsGadget)) {
        QJsonObject result;
        const auto *meta = value.metaType().metaObject();
        for (int i = 0; i < meta->propertyCount(); ++i) {
            const auto property = meta->property(i);
            result[property.name()] = jsonValue(property.readOnGadget(value.constData()));
        }
        return result;
    }
    return QJsonValue::fromVariant(value);
}

QJsonObject serializeSelection(const SelectionModel &selection)
{
    QJsonObject result;
    const auto *meta = selection.metaObject();
    for (int i = QObject::staticMetaObject.propertyCount(); i < meta->propertyCount(); ++i) {
        const auto property = meta->property(i);
        if (QByteArrayView(property.name()) != "tools") {
            result[property.name()] = jsonValue(property.read(&selection));
        }
    }
    QJsonArray tools;
    for (const auto &entry : selection.appChoices()) {
        auto tool = QJsonObject::fromVariantMap(entry.toMap());
        tool.insert("selected", selection.isToolSelected(tool.value("id").toString()));
        tools.append(tool);
    }
    result.insert("tools", tools);
    return result;
}

// Fixture fields use the same names and types as the state exposed to QML.
template <typename T> T fixtureProperties(const QJsonObject &fields)
{
    T result{};
    const auto &meta = T::staticMetaObject;
    for (int i = 0; i < meta.propertyCount(); ++i) {
        const auto property = meta.property(i);
        const auto field = fields.value(property.name());
        if (property.isWritable() && !field.isUndefined()) {
            property.writeOnGadget(&result, field.toVariant());
        }
    }
    return result;
}

QString fillerActionName(Filler::Action action)
{
    if (action == Filler::Action::None) {
        return {};
    }
    const auto actions = QMetaEnum::fromType<Filler::Action>();
    return QString::fromLatin1(actions.valueToKey(static_cast<int>(action))).toLower();
}

FillerStatus::Phase fillerPhase(const QJsonObject &fields)
{
    if (fields.value("cancelling").toBool()) {
        return FillerStatus::Phase::Stopping;
    }
    if (fields.value("busy").toBool()) {
        return FillerStatus::Phase::Running;
    }
    if (!fields.value("error").toString().isEmpty()) {
        return FillerStatus::Phase::Idle;
    }
    if (fields.value("cancelled").toBool()) {
        return FillerStatus::Phase::Stopped;
    }
    return fields.value("finished").toBool() ? FillerStatus::Phase::Finished
                                             : FillerStatus::Phase::Idle;
}

QString applyFixture(Application &app, const QJsonObject &action)
{
    if (!app.jobs()->simulated()) {
        return "Fixtures require simulation or Developer Mode";
    }
    const auto value = action.value("state").toObject();
    const auto source = value.value("device").toObject();
    auto device = fixtureProperties<DeviceInfo>(source);
    device.volume = source.value("volume").toString().toUtf8();
    const auto transport = source.value("transport").toString();
    if (transport == "mtp") {
        device.transport = StorageTransport::Mtp;
    } else if (transport == "filesystem") {
        device.transport = StorageTransport::Filesystem;
    }
    DeviceFixture fixture;
    fixture.connected = !device.id.isEmpty();
    fixture.commandError = value.value("commandError").toString();
    const auto agent = value.value("agent").toObject();
    fixture.agent = fixtureProperties<AgentStatus>(agent);
    fixture.busy = agent.value("busy").toBool();
    if (fixture.agent.deviceIdentity.isEmpty()) {
        fixture.agent.deviceIdentity = device.id;
    }
    if (fixture.agent.paired) {
        if (!GoldFiles::validSession(fixture.agent.session)) {
            fixture.agent.session = QUuid::createUuid().toString(QUuid::Id128);
        }
        if (fixture.agent.platform.isEmpty()) {
            fixture.agent.platform =
                AppCatalog::platformForDevice(fixture.agent.model, fixture.agent.firmware);
        }
    }
    fixture.downloads = fixtureProperties<DownloadStatus>(value.value("downloads").toObject());
    fixture.progress = fixtureProperties<StorageProgress>(value.value("progress").toObject());
    auto filler = value.value("filler").toObject();
    const auto actionName = filler.take("action").toString();
    fixture.filler = fixtureProperties<FillerStatus>(filler);
    fixture.filler.space = fixtureProperties<FillerSpace>(filler);
    fixture.filler.phase = fillerPhase(filler);
    const auto actions = QMetaEnum::fromType<Filler::Action>();
    for (int i = 0; i < actions.keyCount(); ++i) {
        const auto candidate = static_cast<Filler::Action>(actions.value(i));
        if (fillerActionName(candidate) == actionName) {
            fixture.filler.action = candidate;
            break;
        }
    }
    app.devices()->setFixtureDevice(device);
    app.jobs()->setFixture(fixture);
    return {};
}

bool rewindToStage(OperationController &operation, int stage)
{
    while (operation.status().stage() > stage) {
        if (!operation.back()) {
            return false;
        }
    }
    return operation.status().stage() == stage;
}

QString selectScenario(Application &app, const QString &name)
{
    if (!app.jobs()->simulated()) {
        return "Scenarios require Developer Mode or --simulator";
    }
    if (name == "language") {
        app.preferences()->showLanguageSelection();
        return {};
    }
    const auto stage = OperationStage::indexOf(name);
    if (stage <= OperationStage::Device && name != "normal" && name != "supported" &&
        name != "newer" && name != "unsupported" && name != "empty") {
        return "Unknown scenario: " + name;
    }
    app.operation()->reset();
    app.selection()->reset();
    if (name == "empty") {
        app.setDevice({}, {});
        app.preferences()->showLanguageSelection();
        return {};
    }
    if (name == "newer") {
        app.setDevice("PW6", "5.19.6");
    } else {
        app.setDevice("PW2", name == "unsupported" ? "5.99.0" : "5.12.2.2");
    }
    if (stage > OperationStage::Device) {
        app.operation()->setToolSelected(AppCatalog::KOReaderId, true);
        if (!app.operation()->preview(stage)) {
            return "Unknown scenario: " + name;
        }
    }
    app.preferences()->acceptLanguage();
    return {};
}

QString navigate(OperationController &operation, const QString &page)
{
    const int stage = OperationStage::indexOf(page);
    if (stage < 0) {
        return "Unknown page";
    }
    if (stage > operation.status().stage()) {
        return "Use next to complete steps in order, or load a simulator scenario";
    }
    if (!rewindToStage(operation, stage)) {
        return "Cannot move back to that page from the current step";
    }
    return {};
}

QString setDevice(Application &app, const QJsonObject &request)
{
    const auto model = request.value("model").toString();
    const auto models = knownKindleModels();
    if (!model.isEmpty() && std::none_of(models.cbegin(), models.cend(), [&](const auto &entry) {
            return entry.id == model;
        })) {
        return "Unknown Kindle model";
    }
    app.setDevice(model, request.value("firmware").toString());
    return {};
}
} // namespace

QString configurePreview(Application &app, const QCommandLineParser &parser)
{
    const QString page = parser.value("page");
    const int pageStage = OperationStage::indexOf(page);
    if (parser.isSet("page") && page != "language" && pageStage < 0) {
        return "Unknown page: " + page;
    }
    QString scenario = parser.value("scenario");
    if (scenario == "complete") {
        scenario = "done";
    }
    if (!scenario.isEmpty()) {
        if (const auto error = selectScenario(app, scenario); !error.isEmpty()) {
            return error;
        }
    }
    if (pageStage > OperationStage::Device && !selectScenario(app, page).isEmpty()) {
        return "Could not preview page: " + page;
    }
    if (pageStage == OperationStage::Device && !rewindToStage(*app.operation(), pageStage)) {
        return "Could not preview page: " + page;
    }
    if (pageStage >= 0 || OperationStage::indexOf(scenario) > OperationStage::Device) {
        app.setSurface(Surface::Wizard);
    }

    if (parser.isSet("language") || pageStage >= 0) {
        app.preferences()->acceptLanguage();
    } else if (page == "language") {
        app.preferences()->showLanguageSelection();
    }

    if (parser.isSet("userstore")) {
        const auto path = parser.value("userstore");
        if (path.isEmpty()) {
            return "--userstore requires a directory path.";
        }
        app.devices()->setFixtureRoot(QDir(path).absolutePath());
    }
    return {};
}

namespace
{
using Action = void (*)(Application &, const QJsonObject &);

const QHash<QString, Action> actions{
    {"developer-mode",
     [](Application &app, const auto &request) {
         app.setDeveloperMode(request.value("enabled").toBool());
     }},
    {"surface",
     [](Application &app, const auto &request) {
         app.openSurface(request.value("name").toString());
     }},
    {"close-logs",
     [](Application &app, const auto &) {
         if (app.surface() == Surface::Logs) {
             app.goBack();
         }
     }},
    {"accept-language",
     [](Application &app, const auto &) { app.preferences()->acceptLanguage(); }},
    {"show-language",
     [](Application &app, const auto &) { app.preferences()->showLanguageSelection(); }},
    {"rescan", [](Application &app, const auto &) { app.devices()->refresh(true); }},
    {"refresh-catalog",
     [](Application &app, const auto &) {
         app.selection()->refreshCatalog();
         app.catalogs()->refresh();
     }},
    {"skip-filler",
     [](Application &app, const auto &request) {
         app.setSkipFiller(request.value("enabled").toBool());
     }},
    {"uninstall-app",
     [](Application &app, const auto &request) {
         app.operation()->uninstallApp(request.value("name").toString());
     }},
    {"retry-management",
     [](Application &app, const auto &) { app.operation()->retryManagement(); }},
    {"disconnect-agent", [](Application &app, const auto &) { app.operation()->disconnect(); }},
    {"retry-task", [](Application &app, const auto &) { app.operation()->retry(); }},
    {"stop-task", [](Application &app, const auto &) { app.operation()->stop(); }},
    {"reset", [](Application &app, const auto &) { app.operation()->reset(); }}};

QString checked(bool ok, const QString &error)
{
    return ok ? QString{} : error;
}

QString applyCheckedCommand(Application &app, const QString &command, const QJsonObject &request)
{
    const auto name = request.value("name").toString();
    auto &operation = *app.operation();
    if (command == "fixture") {
        return applyFixture(app, request);
    }
    if (command == "scenario") {
        return selectScenario(app, name);
    }
    if (command == "mock-connected") {
        if (!app.developerMode()) {
            return "Mock connection requires Developer Mode";
        }
        app.setMockConnected(request.value("connected").toBool());
        return {};
    }
    if (command == "language") {
        return checked(app.preferences()->setLanguage(request.value("code").toString()),
                       "Unknown or unavailable language");
    }
    if (command == "bundle-url") {
        return checked(app.setBundleUrl(request.value("url").toString()),
                       "Invalid bundle server URL or setup is already running");
    }
    if (command == "select-mount") {
        return checked(app.devices()->select(request.value("path").toString()),
                       "Unknown mounted Kindle");
    }
    if (command == "set-device") {
        return setDevice(app, request);
    }
    if (command == "select-method") {
        const auto id = request.value("id").toString();
        app.setSelectedMethod(id);
        return checked(app.selection()->selectedMethod() == id,
                       "Method is not compatible with this device and firmware");
    }
    if (command == "preview-method") {
        return checked(app.setPreviewMethod(name),
                       "This method has no supported preview device and firmware");
    }
    if (command == "navigate") {
        return navigate(operation, request.value("page").toString());
    }
    if (command == "preview") {
        return checked(
            operation.preview(request.value("stage").toInt(), request.value("index").toInt()),
            "Screen previews require Developer Mode or the simulator");
    }
    if (command == "tool") {
        return checked(operation.setToolSelected(name, request.value("selected").toBool(true)),
                       "Unknown or unavailable tool");
    }
    if (command == "install-apps") {
        return checked(operation.installSelectedApps(), "App installation is not ready");
    }
    if (command == "start-unlock" || command == "restart-unlock") {
        if (command == "restart-unlock") {
            operation.reset();
        }
        return checked(app.startUnlock(), "This device is not supported");
    }
    if (command == "next") {
        return checked(operation.next(), "Complete this step before continuing");
    }
    if (command == "back") {
        const bool moved = operation.back();
        if (operation.status().atDeviceStage()) {
            app.setSurface(Surface::Home);
        }
        return checked(moved, "Already at the first step");
    }
    return "Unknown command";
}
} // namespace

QJsonObject SimulatorServer::dispatch(const QJsonObject &request)
{
    const auto command = request.value("command").toString();
    if (command.isEmpty()) {
        return {{"ok", false}, {"error", "A command is required"}};
    }
    if (command == "state") {
        return state();
    }
    if (command == "logs") {
        return {{"text", DiagnosticLog::instance().text()}};
    }
    if (command == "quit") {
        QTimer::singleShot(100, QCoreApplication::instance(), &QCoreApplication::quit);
        return {{"ok", true}};
    }
    if (command == "screenshot") {
        const auto path = request.value("path").toString();
        const auto error = saveScreenshot(path);
        return error.isEmpty() ? QJsonObject{{"ok", true}, {"path", path}}
                               : QJsonObject{{"ok", false}, {"error", error}};
    }
    if (command == "resize") {
        return resizeWindow(request);
    }
    if (command == "key") {
        return sendKey(request);
    }
    if (command == "tap") {
        return tapWindow(request);
    }
    if (const auto action = actions.value(command)) {
        action(m_app, request);
        return state();
    }
    const auto error = applyCheckedCommand(m_app, command, request);
    return error.isEmpty() ? state() : QJsonObject{{"error", error}};
}

namespace
{
QJsonObject storageDetails(const DeviceInfo &device)
{
    QJsonObject fields;
    if (!device.evidence.isEmpty()) {
        fields["evidence"] = device.evidence;
    }
    if (!device.connection.isEmpty()) {
        fields["modelCode"] = device.modelCode;
        fields["usbRevision"] = device.usbRevision;
    }
    if (!device.modelEvidence.isEmpty()) {
        fields["modelEvidence"] = device.modelEvidence;
        fields["storageBytes"] = device.storageBytes;
    }
    if (!device.mountPath.isNull()) {
        fields["mountPath"] = device.mountPath;
    }
    if (!device.mtp) {
        return fields;
    }
    const auto &mtp = *device.mtp;
    fields["writable"] = mtp.capacity.writable;
    fields["readOnly"] = !mtp.capacity.writable;
    fields["freeBytes"] = mtp.capacity.available;
    fields["totalBytes"] = mtp.capacity.total;
    if (mtp.storageId) {
        fields["storageId"] = qint64(mtp.storageId);
    }
    if (mtp.sessionId) {
        fields["sessionId"] = qint64(mtp.sessionId);
        fields["capabilities"] = QJsonObject{{"read", true},
                                             {"write", mtp.capacity.writable},
                                             {"browserPreload", false},
                                             {"filesystem", false}};
    }
    return fields;
}
} // namespace

QJsonObject SimulatorServer::state() const
{
    const auto *operation = m_app.operation();
    const auto *jobs = m_app.jobs();
    const auto progress = jsonValue(QVariant::fromValue(jobs->progress()));
    const auto fillerStatus = jobs->fillerStatus();
    auto filler = jsonValue(QVariant::fromValue(fillerStatus)).toObject();
    filler.insert("action", fillerActionName(fillerStatus.action));
    filler.insert("progress", progress);
    QJsonArray pairings;
    for (const auto &pairing : jobs->pairedDevices()) {
        pairings.append(jsonValue(QVariant::fromValue(pairing)));
    }
    const auto saved = m_app.savedDevice().pairing;
    QJsonArray mounted;
    for (const auto &device : m_app.devices()->devices()) {
        auto fields = storageDetails(device);
        fields["id"] = device.id;
        fields["connectionId"] = device.connection;
        fields["modelId"] = device.model;
        fields["name"] = device.name;
        fields["firmware"] = device.firmware;
        fields["firmwareFromSettings"] = device.firmwareFromSettings;
        fields["enteredFirmware"] = device.enteredFirmware;
        fields["oxygenSession"] = device.session;
        fields["path"] = device.root;
        fields["storageDevice"] = QString::fromLocal8Bit(device.volume);
        fields["storageKey"] = device.storageKey;
        fields["status"] = device.status;
        fields["statusText"] = device.statusText;
        fields["transport"] = device.transport == StorageTransport::Mtp ? "mtp" : "usb";
        fields["fixture"] = device.fixture;
        fields["mountBusy"] = device.mounting;
        fields["mountError"] = device.mountError;
        fields["mountMessage"] = device.mountMessage;
        mounted.append(fields);
    }
    return {{"selection", serializeSelection(*m_app.selection())},
            {"operation", jsonValue(QVariant::fromValue(operation->status()))},
            {"management", jsonValue(QVariant::fromValue(operation->management()))},
            {"agent", jsonValue(QVariant::fromValue(jobs->agentStatus()))},
            {"downloads", jsonValue(QVariant::fromValue(jobs->downloads()))},
            {"filler", filler},
            {"progress", progress},
            {"device", jsonValue(QVariant::fromValue(m_app.devices()->current()))},
            {"mountedKindles", mounted},
            {"pairedDevices", pairings},
            {"pairedDevice",
             saved.id.isEmpty() ? QJsonObject{} : jsonValue(QVariant::fromValue(saved))},
            {"simulated", m_app.simulated()},
            {"developerMode", m_app.developerMode()},
            {"surface", m_app.surfaceId()},
            {"language", m_app.preferences()->language()},
            {"bundleUrl", m_app.preferences()->bundleUrl()},
            {"languageChosen", m_app.preferences()->languageChosen()},
            {"page",
             m_app.preferences()->languageChosen() ? OperationStage::id(operation->status().stage())
                                                   : "language"}};
}
