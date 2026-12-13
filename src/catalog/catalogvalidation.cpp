#include "catalogdata.h"
#include "devices/kindleusb.h"
#include "recipe.h"
#include "unlockcatalog.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>

#include <algorithm>
#include <initializer_list>

namespace
{
bool validId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9_.+-]*\\z"));
    return pattern.match(id).hasMatch();
}

bool stringList(const QJsonValue &value)
{
    const auto list = value.toArray();
    return value.isArray() && std::all_of(list.begin(), list.end(), [](const QJsonValue &item) {
               return !item.toString().isEmpty();
           });
}

bool validRule(const QJsonObject &rule)
{
    if (!stringList(rule.value("models"))) {
        return false;
    }
    for (const auto *field : {"versions", "accepted", "denied"}) {
        const auto value = rule.value(field);
        if (value.isUndefined()) {
            continue;
        }
        const auto versions = value.toArray();
        if (!value.isArray() ||
            !std::all_of(versions.begin(), versions.end(), [](const QJsonValue &version) {
                return UnlockCatalog::firmwareValid(version.toString());
            })) {
            return false;
        }
    }
    if (rule.contains("versions")) {
        return !rule.contains("minimum") && !rule.contains("maximum");
    }
    const auto minimum = rule.value("minimum").toString();
    const auto maximum = rule.value("maximum").toString();
    return UnlockCatalog::firmwareValid(minimum) &&
           (!rule.contains("maximum") || (UnlockCatalog::firmwareValid(maximum) &&
                                          QVersionNumber::fromString(minimum).normalized() <=
                                              QVersionNumber::fromString(maximum).normalized()));
}

bool validMethod(const QJsonObject &method)
{
    for (const auto *field : {"offline", "resetsDevice", "enabled"}) {
        const auto value = method.value(field);
        if (!value.isUndefined() && !value.isBool()) {
            return false;
        }
    }
    const auto priority = method.value("automaticPriority");
    if (!priority.isUndefined() &&
        (!priority.isDouble() || priority.toDouble() != priority.toInt())) {
        return false;
    }
    const auto matches = method.value("matches").toArray();
    return !method.value("detail").toString().isEmpty() &&
           !method.value("tooling").toString().isEmpty() && method.value("matches").isArray() &&
           std::all_of(matches.begin(), matches.end(), [](const QJsonValue &match) {
               return validRule(match.toObject());
           });
}

bool validStepField(const QString &key, const QJsonValue &value, bool required)
{
    static const QStringList text{
        "id", "title", "body", "help", "buttonLabel", "operation", "deviceText"};
    static const QStringList lists{"exceptMethods", "exceptMethodIds", "models", "exceptModels"};
    if (text.contains(key)) {
        return value.isString();
    }
    if (key == "verification") {
        return value.isObject();
    }
    if (key == "autoAdvance") {
        return value.isBool();
    }
    if (key == "tooling") {
        return required ? value == "opkg" : !value.toString().isEmpty();
    }
    if (required) {
        return false;
    }
    if (key == "offline" || key == "otaProtection") {
        return value.isBool();
    }
    if (key == "storage") {
        return value == "usb";
    }
    if (key == "tool") {
        return !value.toString().isEmpty();
    }
    return lists.contains(key) && stringList(value);
}

bool validVerification(const QJsonValue &value, QStringView expected)
{
    const auto check = value.toObject();
    const auto type = check.value("type").toString();
    if (expected.isEmpty()) {
        return value.isUndefined() ||
               (check.size() == 1 && (type == "manual" || type == "connected"));
    }
    if (type != expected) {
        return false;
    }
    if (type != "free-space") {
        return check.size() == 1;
    }
    const auto minimum = check.value("minimum").toInteger(-1);
    const auto maximum = check.value("maximum").toInteger(-1);
    return check.size() == 3 && minimum >= 0 && maximum >= minimum;
}

bool validBrowserState(const QJsonValue &value)
{
    const auto state = value.toObject();
    return value.isObject() && !state.value("url").toString().trimmed().isEmpty() &&
           (state.size() == 1 ||
            (state.size() == 2 && state.value("clearKindleBreakLog").isBool()));
}

bool validTextObject(const QJsonValue &value, std::initializer_list<const char *> keys)
{
    const auto object = value.toObject();
    return object.size() == qsizetype(keys.size()) &&
           std::all_of(keys.begin(), keys.end(), [&](const char *key) {
               return !object.value(key).toString().trimmed().isEmpty();
           });
}

bool validUnlockField(const QString &key, const QJsonValue &value, StepAction action)
{
    if (key == "browserState") {
        return action == StepAction::StageAgent && validBrowserState(value);
    }
    if (key == "browserLaunch") {
        return action == StepAction::Manual &&
               validTextObject(value, {"url", "preparedBody", "preparedHelp"});
    }
    if (key == "action") {
        return validTextObject(value, {"label", "surface"});
    }
    return validStepField(key, value, false);
}

bool validStep(const QJsonObject &step, int stage, const RecipeOperation *operation)
{
    const bool unlock = stage == OperationStage::Unlock;
    if (step.value("title").toString().trimmed().isEmpty() ||
        (unlock && step.value("body").toString().trimmed().isEmpty())) {
        return false;
    }
    if (step.contains("operation") && (!operation || operation->stage != stage)) {
        return false;
    }
    if (!validVerification(step.value("verification"),
                           operation ? operation->verification : QStringView{})) {
        return false;
    }
    const auto action = operation ? operation->action : StepAction::Manual;
    const bool mandatory = operation && operation->required;
    for (auto field = step.begin(); field != step.end(); ++field) {
        const bool valid = unlock ? validUnlockField(field.key(), field.value(), action)
                                  : validStepField(field.key(), field.value(), mandatory);
        if (!valid) {
            return false;
        }
    }
    return true;
}

bool validRecipe(const QString &path, const QJsonObject &data)
{
    const auto name = data.value("id").toString();
    const bool unlock = path.startsWith("recipes/unlocks/");
    const int stage = unlock ? OperationStage::Unlock : OperationStage::indexOf(name);
    const auto steps = data.value("steps").toArray();
    const auto prefix = unlock ? "recipes/unlocks/" : "recipes/";
    const int fields = unlock && data.value("offline").isBool() ? 4 : 3;
    if (!validId(name) || path != prefix + name + ".json" ||
        data.value("name").toString().trimmed().isEmpty() || !data.value("steps").isArray() ||
        data.size() != fields) {
        return false;
    }
    if (unlock && steps.size() < 3) {
        return false;
    }

    QSet<StepAction> required;
    for (const auto &operation : recipeOperations) {
        if (operation.stage == stage && operation.required) {
            required.insert(operation.action);
        }
    }
    QSet<QString> ids;
    for (const auto &item : steps) {
        const auto step = item.toObject();
        const auto id = step.value("id").toString();
        const auto *operation = recipeOperation(step.value("operation").toString());
        if (!validId(id) || ids.contains(id) || !validStep(step, stage, operation)) {
            return false;
        }
        ids.insert(id);
        if (!operation || !operation->required) {
            continue;
        }
        if (operation->action == StepAction::Eject && required.contains(StepAction::StageAgent)) {
            return false;
        }
        if (!required.remove(operation->action)) {
            return false;
        }
    }
    return required.isEmpty();
}

} // namespace

bool CatalogData::validDocument(const QString &name, const QJsonObject &data)
{
    if (name.startsWith("recipes/")) {
        return validRecipe(name, data);
    }
    if (name == "kindle-serials.json") {
        return validKindleSerialCatalog(data);
    }
    if (name == "ota-support.json") {
        const auto models = data.value("models").toObject();
        return data.value("models").isObject() &&
               std::all_of(models.begin(), models.end(), [](const QJsonValue &model) {
                   return !model.toObject().value("status").toString().isEmpty();
               });
    }
    const auto entries = data.value("methods");
    if (name != "unlock-methods.json" || !entries.isArray()) {
        return false;
    }
    QSet<QString> ids;
    for (const auto &item : entries.toArray()) {
        const auto row = item.toObject();
        const auto id = row.value("id").toString();
        if (!validId(id) || ids.contains(id) || row.value("name").toString().isEmpty() ||
            !validMethod(row)) {
            return false;
        }
        ids.insert(id);
    }
    return true;
}
