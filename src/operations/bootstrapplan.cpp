#include "bootstrapplan.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVersionNumber>

#include <iterator>

namespace
{
QJsonArray recipe(const QString &name, int stage)
{
    QFile file((stage == 2 ? ":/recipes/unlocks/" : ":/recipes/") + name + ".json");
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

bool included(const QJsonObject &step, const SelectionModel &selection, StorageTransport transport)
{
    const auto method = selection.method();
    const bool ota = selection.otaStatus() != "retired" && !selection.skipFiller();
    if ((step["storage"] == "usb" && transport == StorageTransport::Mtp) ||
        step["exceptMethods"].toArray().contains(method.name) ||
        step["exceptMethodIds"].toArray().contains(method.id)) {
        return false;
    }
    if ((step.contains("otaProtection") && step["otaProtection"].toBool() != ota) ||
        (step.contains("offline") && step["offline"].toBool() != method.offline) ||
        (step.contains("tooling") && step["tooling"].toString() != method.tooling)) {
        return false;
    }
    return (!step.contains("models") || step["models"].toArray().contains(selection.modelId())) &&
           !step["exceptModels"].toArray().contains(selection.modelId()) &&
           (!step.contains("tool") || selection.selectedTools().contains(step["tool"].toString()));
}

bool canPreloadBrowser(const SelectionModel &selection, StorageTransport transport)
{
    const auto version = QVersionNumber::fromString(selection.firmware());
    return transport != StorageTransport::Mtp && version.majorVersion() == 5 &&
           (version <= QVersionNumber(5, 16, 3) ||
            (selection.firmware() == "5.16.5" && selection.methodId() == "winterbreak2"));
}

Instruction instruction(const QString &name, const QJsonObject &step, bool preload)
{
    Instruction result;
    result.id = name + ':' + step["id"].toString();
    result.title = step["title"].toString();
    result.body = step["body"].toString();
    result.help = step["help"].toString();
    result.buttonLabel = step["buttonLabel"].toString();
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
    return result;
}

StepAction action(const QJsonObject &step)
{
    static const QHash<QString, StepAction> operations{
        {"prepare-device", StepAction::PrepareStorage},
        {"finish-device", StepAction::FinishStorage},
        {"stage-gold", StepAction::StageAgent},
        {"eject-device", StepAction::Eject},
        {"verify-gold", StepAction::ConnectAgent},
        {"install-gold-apps", StepAction::InstallApps},
        {"finish-gold", StepAction::FinishSetup}};
    const auto operation = step["operation"].toString();
    if (!operation.isEmpty()) {
        if (!operations.contains(operation)) {
            throw StorageFailure{QStringLiteral("Unknown recipe operation: %1").arg(operation)};
        }
        return operations.value(operation);
    }
    if (!step["downloads"].toArray().isEmpty() ||
        step["verification"].toObject()["type"] == "files") {
        return StepAction::CopyFiles;
    }
    return step["verification"].toObject()["type"] == "connected" ? StepAction::WaitStorage
                                                                  : StepAction::Manual;
}

OperationStep decode(const QString &name, int stage, const QJsonObject &entry, bool preload)
{
    if (entry["id"].toString().isEmpty() || entry["title"].toString().isEmpty()) {
        throw StorageFailure{
            QStringLiteral("An unlock recipe step needs an id and title: %1").arg(name)};
    }
    OperationStep result;
    result.stage = stage;
    result.instruction = instruction(name, entry, preload);
    result.action = action(entry);
    result.automatic = entry["autoAdvance"].toBool();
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

QString substitute(QString text, const SelectionModel &selection)
{
    return text.replace("{model}", selection.modelId()).replace("{firmware}", selection.firmware());
}

void resolvePaths(OperationStep &step, const SelectionModel &selection)
{
    for (auto &payload : step.payloads) {
        payload.url = substitute(payload.url, selection);
        payload.destination = substitute(payload.destination, selection);
        for (auto &entry : payload.entries) {
            entry.source = substitute(entry.source, selection);
            entry.destination = substitute(entry.destination, selection);
        }
    }
    for (auto &file : step.expectedFiles) {
        file.path = substitute(file.path, selection);
    }
}

void appendRecipe(QList<OperationStep> &result,
                  const QString &name,
                  int stage,
                  const SelectionModel &selection,
                  StorageTransport transport)
{
    for (const auto &value : recipe(name, stage)) {
        const auto entry = value.toObject();
        if (!included(entry, selection, transport)) {
            continue;
        }
        auto step = decode(name, stage, entry, canPreloadBrowser(selection, transport));
        resolvePaths(step, selection);
        result.append(step);
    }
}

OperationStep agentStep(const QString &name, int stage, StepAction wanted)
{
    for (const auto &value : recipe(name, stage)) {
        const auto step = decode(name, stage, value.toObject(), false);
        if (step.action == wanted) {
            return step;
        }
    }
    throw StorageFailure{QStringLiteral("Missing agent operation in recipe: %1").arg(name)};
}
} // namespace

QList<OperationStep>
bootstrapPlan(const SelectionModel &selection, StorageTransport transport, QString *error)
{
    QList<OperationStep> result;
    if (selection.methodId().isEmpty()) {
        return result;
    }
    const QList<QPair<QString, int>> recipes{{"prepare", OperationStage::Prepare},
                                             {selection.methodId(), OperationStage::Unlock},
                                             {"setup", OperationStage::Setup},
                                             {"tools", OperationStage::Tools}};
    try {
        for (const auto &[name, stage] : recipes) {
            appendRecipe(result, name, stage, selection, transport);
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

QList<OperationStep> agentSetupPlan(bool installApps, QString *error)
{
    QList<OperationStep> result;
    try {
        if (installApps) {
            result.append(agentStep("setup", OperationStage::Setup, StepAction::InstallApps));
        }
        result.append(agentStep("tools", OperationStage::Tools, StepAction::FinishSetup));
    } catch (const StorageFailure &failure) {
        if (error) {
            *error = failure.message;
        }
        return {};
    }
    return result;
}
