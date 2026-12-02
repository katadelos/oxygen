#include "bootstrapplan.h"

#include "catalog/catalogdata.h"
#include "catalog/unlockcatalog.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVersionNumber>

#include <iterator>

namespace
{
struct RecipeContext {
    QString model, firmware;
    UnlockMethod method;
    QStringList apps;
    StorageTransport transport;
    bool otaProtection;
};

QJsonArray recipe(const QString &name, int stage)
{
    if (stage != OperationStage::Unlock) {
        return CatalogData::document("recipes/" + name + ".json").value("steps").toArray();
    }
    QFile file(":/recipes/unlocks/" + name + ".json");
    QJsonParseError error;
    if (!file.open(QIODevice::ReadOnly)) {
        throw StorageFailure{QStringLiteral("Could not read unlock recipe: %1").arg(name)};
    }
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.object()["steps"].isArray()) {
        throw StorageFailure{QStringLiteral("Invalid unlock recipe: %1").arg(name)};
    }
    return document.object()["steps"].toArray();
}

bool included(const QJsonObject &step, const RecipeContext &context)
{
    const auto &method = context.method;
    if ((step["storage"] == "usb" && context.transport == StorageTransport::Mtp) ||
        step["exceptMethods"].toArray().contains(method.name) ||
        step["exceptMethodIds"].toArray().contains(method.id)) {
        return false;
    }
    if ((step.contains("otaProtection") &&
         step["otaProtection"].toBool() != context.otaProtection) ||
        (step.contains("offline") && step["offline"].toBool() != method.offline) ||
        (step.contains("tooling") && step["tooling"].toString() != method.tooling)) {
        return false;
    }
    return (!step.contains("models") || step["models"].toArray().contains(context.model)) &&
           !step["exceptModels"].toArray().contains(context.model) &&
           (!step.contains("tool") || context.apps.contains(step["tool"].toString()));
}

bool canPreloadBrowser(const RecipeContext &context)
{
    const auto version = QVersionNumber::fromString(context.firmware);
    return context.transport != StorageTransport::Mtp && version.majorVersion() == 5 &&
           (version <= QVersionNumber(5, 16, 3) ||
            (context.firmware == "5.16.5" && context.method.id == "winterbreak2"));
}

void deviceInstruction(Instruction &result, const QJsonObject &step, bool preload)
{
    if (step.contains("prompt")) {
        const auto key = step["prompt"].toString();
        const auto prompts = CatalogData::document(QStringLiteral("recipes/device-prompts.json"))
                                 .value("prompts").toObject();
        const auto prompt = prompts.value(key).toObject();
        result.title = prompt.value("title").toString();
        if (!step.contains("body")) {
            result.body = prompt.value("body").toString();
        }
        if (result.title.isEmpty() || result.body.isEmpty()) {
            throw StorageFailure{QStringLiteral("Incomplete device prompt: %1").arg(key)};
        }
    }
    result.deviceText = step["deviceText"].toString();
    const auto action = step["action"].toObject();
    result.actionLabel = action["label"].toString();
    result.actionSurface = action["surface"].toString();
    const auto browser = step["browserLaunch"].toObject();
    if (!browser.isEmpty()) {
        if (preload) {
            result.body = browser["preparedBody"].toString();
            result.help = browser["preparedHelp"].toString();
        } else {
            result.deviceText = browser["url"].toString();
        }
    }
}

StepAction action(const QJsonObject &step, int stage)
{
    struct Operation {
        OperationStage::Index stage;
        StepAction action;
    };
    static const QHash<QString, Operation> operations{
        {"prepare-device", {OperationStage::Prepare, StepAction::PrepareStorage}},
        {"finish-device", {OperationStage::Unlock, StepAction::FinishStorage}},
        {"stage-gold", {OperationStage::Unlock, StepAction::StageAgent}},
        {"eject-device", {OperationStage::Unlock, StepAction::Eject}},
        {"verify-gold", {OperationStage::Setup, StepAction::ConnectAgent}},
        {"install-gold-apps", {OperationStage::Setup, StepAction::InstallApps}},
        {"finish-gold", {OperationStage::Tools, StepAction::FinishSetup}}};
    const bool bundled = stage == OperationStage::Unlock;
    const auto operation = step["operation"].toString();
    if (!operation.isEmpty()) {
        const auto found = operations.constFind(operation);
        if (found == operations.cend() || (!bundled && found->stage != stage)) {
            throw StorageFailure{QStringLiteral("Unknown recipe operation: %1").arg(operation)};
        }
        return found->action;
    }
    const auto verification = step["verification"].toObject().value("type");
    if (bundled && (!step["downloads"].toArray().isEmpty() || verification == "files")) {
        return StepAction::CopyFiles;
    }
    return verification == "connected" ? StepAction::WaitStorage : StepAction::Manual;
}

OperationStep decode(const QString &name, int stage, const QJsonObject &entry, bool preload)
{
    OperationStep result;
    const bool bundled = stage == OperationStage::Unlock;
    const auto id = entry["id"].toString();
    auto &instruction = result.instruction;
    instruction.id = name + ':' + id;
    instruction.title = entry["title"].toString();
    instruction.body = entry["body"].toString();
    instruction.help = entry["help"].toString();
    instruction.buttonLabel = entry["buttonLabel"].toString();
    if (bundled) {
        deviceInstruction(instruction, entry, preload);
    }
    if (id.isEmpty() || instruction.title.isEmpty()) {
        throw StorageFailure{
            QStringLiteral("An unlock recipe step needs an id and title: %1").arg(name)};
    }
    result.stage = stage;
    result.action = action(entry, stage);
    result.automatic = entry["autoAdvance"].toBool();
    if (!bundled) {
        return result;
    }
    if (preload) {
        const auto browser = entry["browserState"].toObject();
        result.browserUrl = browser["url"].toString();
        result.clearBrowserLog = browser["clearKindleBreakLog"].toBool();
    }
    for (const auto &value : entry["downloads"].toArray()) {
        const auto download = value.toObject();
        Payload payload{download["url"].toString(), download["destination"].toString(), {}};
        for (const auto &item : download["entries"].toArray()) {
            const auto file = item.toObject();
            payload.entries.append(
                PayloadFile{file["member"].toString(), file["destination"].toString()});
        }
        result.payloads.append(payload);
    }
    for (const auto &value : entry["verification"].toObject()["files"].toArray()) {
        const auto file = value.toObject();
        result.expectedFiles.append(
            ExpectedFile{file["path"].toString(), file["minimumBytes"].toInteger()});
    }
    return result;
}

QString substitute(QString text, const RecipeContext &context)
{
    return text.replace("{model}", context.model).replace("{firmware}", context.firmware);
}

void resolvePaths(OperationStep &step, const RecipeContext &context)
{
    for (auto &payload : step.payloads) {
        payload.url = substitute(payload.url, context);
        payload.destination = substitute(payload.destination, context);
        for (auto &entry : payload.entries) {
            entry.source = substitute(entry.source, context);
            entry.destination = substitute(entry.destination, context);
        }
    }
    for (auto &file : step.expectedFiles) {
        file.path = substitute(file.path, context);
    }
}

void appendRecipe(QList<OperationStep> &result,
                  const QString &name,
                  int stage,
                  const RecipeContext &context)
{
    const bool preload = stage == OperationStage::Unlock && canPreloadBrowser(context);
    for (const auto &value : recipe(name, stage)) {
        const auto entry = value.toObject();
        if (!included(entry, context)) {
            continue;
        }
        auto step = decode(name, stage, entry, preload);
        if (stage == OperationStage::Unlock) {
            resolvePaths(step, context);
        }
        result.append(step);
    }
}

UnlockMethod pairedMethod(const QString &id)
{
    UnlockMethod method{id, {}, QStringLiteral("opkg"), false};
    for (const auto &value : UnlockCatalog::methods()) {
        const auto entry = value.toObject();
        if (entry.value("id") == id) {
            method.name = entry.value("name").toString();
            method.offline = entry.value("offline").toBool();
            break;
        }
    }
    return method;
}
} // namespace

QList<OperationStep>
bootstrapPlan(const SelectionModel &selection, StorageTransport transport, QString *error)
{
    QList<OperationStep> result;
    const auto method = selection.method();
    if (method.id.isEmpty()) {
        return result;
    }
    const RecipeContext context{selection.modelId(),
                                selection.firmware(),
                                method,
                                selection.selectedTools(),
                                transport,
                                selection.otaStatus() != "retired" && !selection.skipFiller()};
    const QList<QPair<QString, int>> recipes{{"prepare", OperationStage::Prepare},
                                             {method.id, OperationStage::Unlock},
                                             {"setup", OperationStage::Setup},
                                             {"tools", OperationStage::Tools}};
    try {
        for (const auto &[name, stage] : recipes) {
            appendRecipe(result, name, stage, context);
        }
    } catch (const StorageFailure &failure) {
        if (error) {
            *error = failure.message;
        }
        return {};
    }
    return result;
}

namespace
{
constexpr struct {
    const char *id;
    const char *title;
} stageLabels[] = {{"device", QT_TRANSLATE_NOOP("Workflow", "Your Kindle")},
                   {"prepare", QT_TRANSLATE_NOOP("Workflow", "Get ready")},
                   {"unlock", QT_TRANSLATE_NOOP("Workflow", "Prepare device")},
                   {"setup", QT_TRANSLATE_NOOP("Workflow", "Install apps")},
                   {"tools", QT_TRANSLATE_NOOP("Workflow", "Finish setup")},
                   {"done", QT_TRANSLATE_NOOP("Workflow", "All set")}};

constexpr int stageCount = std::size(stageLabels);
static_assert(stageCount == OperationStage::Done + 1);
} // namespace

int OperationStage::indexOf(QStringView name)
{
    for (int index = 0; index < stageCount; ++index) {
        if (name == QLatin1StringView(stageLabels[index].id)) {
            return index;
        }
    }
    return -1;
}

QString OperationStage::id(int index)
{
    return index >= 0 && index < stageCount ? QString::fromLatin1(stageLabels[index].id)
                                            : QString();
}

QStringList OperationStatus::stages()
{
    QStringList titles;
    for (const auto &stage : stageLabels) {
        titles.append(QCoreApplication::translate("Workflow", stage.title));
    }
    return titles;
}

QList<OperationStep> agentSetupPlan(const AgentStatus &agent,
                                   StorageTransport transport,
                                   bool skipFiller,
                                   QString *error)
{
    QList<OperationStep> result;
    const RecipeContext context{agent.model,
                                agent.firmware,
                                pairedMethod(agent.method),
                                agent.requestedApps,
                                transport,
                                UnlockCatalog::otaStatus(agent.model) != "retired" && !skipFiller};
    try {
        appendRecipe(result, "setup", OperationStage::Setup, context);
        appendRecipe(result, "tools", OperationStage::Tools, context);
        result.removeIf([&agent](const OperationStep &step) {
            return step.action == StepAction::ConnectAgent ||
                   (step.action == StepAction::InstallApps && agent.appsInstalled);
        });
    } catch (const StorageFailure &failure) {
        if (error) {
            *error = failure.message;
        }
        return {};
    }
    return result;
}
