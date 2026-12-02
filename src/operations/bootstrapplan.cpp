#include "bootstrapplan.h"

#include "catalog/catalogdata.h"
#include "catalog/unlockcatalog.h"

#include <QCoreApplication>
#include <QJsonArray>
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
    const auto operation = step["operation"].toString();
    if (!operation.isEmpty()) {
        const auto found = operations.constFind(operation);
        if (found == operations.cend() || found->stage != stage) {
            throw StorageFailure{QStringLiteral("Unknown recipe operation: %1").arg(operation)};
        }
        return found->action;
    }
    const auto verification = step["verification"].toObject().value("type");
    return verification == "connected" ? StepAction::WaitStorage : StepAction::Manual;
}

Instruction instruction(const QString &name, const QJsonObject &entry, bool preload)
{
    Instruction text;
    text.id = name + ':' + entry["id"].toString();
    text.title = entry["title"].toString();
    text.body = entry["body"].toString();
    text.help = entry["help"].toString();
    text.buttonLabel = entry["buttonLabel"].toString();
    text.deviceText = entry["deviceText"].toString();
    const auto action = entry["action"].toObject();
    text.actionLabel = action["label"].toString();
    text.actionSurface = action["surface"].toString();
    const auto browser = entry["browserLaunch"].toObject();
    if (!browser.isEmpty()) {
        if (preload) {
            text.body = browser["preparedBody"].toString();
            text.help = browser["preparedHelp"].toString();
        } else {
            text.deviceText = browser["url"].toString();
        }
    }
    return text;
}

OperationStep operationStep(const QString &name, int stage, const QJsonObject &entry, bool preload = false)
{
    OperationStep result;
    result.stage = stage;
    result.instruction = instruction(name, entry, preload);
    result.action = action(entry, stage);
    result.automatic = entry["autoAdvance"].toBool();
    if (preload) {
        const auto browser = entry["browserState"].toObject();
        result.browserUrl = browser["url"].toString();
        result.clearBrowserLog = browser["clearKindleBreakLog"].toBool();
    }
    return result;
}

void appendDeviceRecipe(QList<OperationStep> &result, const RecipeContext &context)
{
    const auto &name = context.method.id;
    const auto steps = CatalogData::document("recipes/unlocks/" + name + ".json").value("steps").toArray();
    const bool preload = canPreloadBrowser(context);
    for (const auto &value : steps) {
        const auto entry = value.toObject();
        if (!included(entry, context)) {
            continue;
        }
        result.append(operationStep(name, OperationStage::Unlock, entry, preload));
    }
}

void appendCommonRecipe(QList<OperationStep> &result, int stage, const RecipeContext &context)
{
    const auto name = OperationStage::id(stage);
    const auto steps = CatalogData::document("recipes/" + name + ".json").value("steps").toArray();
    for (const auto &value : steps) {
        const auto entry = value.toObject();
        if (included(entry, context)) {
            result.append(operationStep(name, stage, entry));
        }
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
    try {
        appendCommonRecipe(result, OperationStage::Prepare, context);
        appendDeviceRecipe(result, context);
        appendCommonRecipe(result, OperationStage::Setup, context);
        appendCommonRecipe(result, OperationStage::Tools, context);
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
        appendCommonRecipe(result, OperationStage::Setup, context);
        appendCommonRecipe(result, OperationStage::Tools, context);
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
