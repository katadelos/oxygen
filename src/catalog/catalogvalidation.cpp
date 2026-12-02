#include "catalogdata.h"

#include "devices/kindleusb.h"
#include "unlockcatalog.h"

#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>

#include <algorithm>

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
           (!rule.contains("maximum") ||
            (UnlockCatalog::firmwareValid(maximum) &&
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

bool validApp(const QJsonObject &app)
{
    for (const auto *field : {"category", "description", "glyph"}) {
        if (app.value(field).toString().isEmpty()) {
            return false;
        }
    }
    return stringList(app.value("platforms")) &&
           (!app.contains("minFirmware") ||
            UnlockCatalog::firmwareValid(app.value("minFirmware").toString()));
}

bool validStepField(const QString &key, const QJsonValue &value, bool required)
{
    static const QStringList text{"id", "title", "body", "help", "buttonLabel", "operation",
                                  "deviceText"};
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

bool validVerification(const QJsonValue &value, const QString &expected)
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

bool validRecipe(const QString &path, const QJsonObject &data)
{
    struct NativeStep {
        QString stage, verification;
        bool required;
    };
    static const QHash<QString, NativeStep> operations{
        {"prepare-device", {"prepare", "free-space", false}},
        {"verify-gold", {"setup", "gold-ready", false}},
        {"install-gold-apps", {"setup", "gold-apps", true}},
        {"finish-gold", {"tools", "gold-finished", true}}};
    const auto stage = data.value("id").toString();
    if (path != "recipes/" + stage + ".json" || data.size() != 3 ||
        data.value("name").toString().isEmpty() || !data.value("steps").isArray()) {
        return false;
    }
    // Paired setup resumes with the user's selected apps and must reach completion.
    QSet<QString> required;
    for (auto it = operations.begin(); it != operations.end(); ++it) {
        if (it->stage == stage && it->required) {
            required.insert(it.key());
        }
    }
    QSet<QString> ids;
    for (const auto &item : data.value("steps").toArray()) {
        const auto step = item.toObject();
        const auto id = step.value("id").toString();
        if (!validId(id) || ids.contains(id) || step.value("title").toString().isEmpty()) {
            return false;
        }
        ids.insert(id);
        const QString operation = step.value("operation").toString();
        const auto native = operations.constFind(operation);
        if (step.contains("operation") && (native == operations.cend() || native->stage != stage)) {
            return false;
        }
        const bool mandatory = native != operations.cend() && native->required;
        if (mandatory && !required.remove(operation)) {
            return false;
        }
        for (auto field = step.begin(); field != step.end(); ++field) {
            if (!validStepField(field.key(), field.value(), mandatory)) {
                return false;
            }
        }
        const auto verification = native == operations.cend() ? QString() : native->verification;
        if (!validVerification(step.value("verification"), verification)) {
            return false;
        }
    }
    return required.isEmpty();
}

bool validBrowserState(const QJsonValue &value)
{
    const auto state = value.toObject();
    return value.isObject() && !state.value("url").toString().trimmed().isEmpty() &&
           (state.size() == 1 ||
            (state.size() == 2 && state.value("clearKindleBreakLog").isBool()));
}

bool validBrowserLaunch(const QJsonValue &value)
{
    const auto launch = value.toObject();
    if (!value.isObject() || launch.size() != 3) {
        return false;
    }
    for (const auto *key : {"url", "preparedBody", "preparedHelp"}) {
        if (launch.value(key).toString().trimmed().isEmpty()) {
            return false;
        }
    }
    return true;
}

bool validDeviceRecipe(const QString &path, const QJsonObject &data)
{
    const auto method = data.value("id").toString();
    const auto steps = data.value("steps").toArray();
    if (!validId(method) || path != "recipes/unlocks/" + method + ".json" ||
        data.value("name").toString().trimmed().isEmpty() || !data.value("steps").isArray() ||
        steps.size() < 3 ||
        (data.size() != 3 &&
         (data.size() != 4 || !data.value("offline").isBool()))) {
        return false;
    }
    QSet<QString> ids;
    int staged = -1;
    int ejected = -1;
    for (int index = 0; index < steps.size(); ++index) {
        const auto step = steps.at(index).toObject();
        const auto id = step.value("id").toString();
        if (!steps.at(index).isObject() || !validId(id) || ids.contains(id) ||
            step.value("title").toString().trimmed().isEmpty() ||
            step.value("body").toString().trimmed().isEmpty()) {
            return false;
        }
        ids.insert(id);
        const auto operation = step.value("operation").toString();
        QString verification;
        if (operation == "stage-gold" && staged < 0) {
            staged = index;
            verification = "gold-staged";
        } else if (operation == "eject-device" && ejected < 0) {
            ejected = index;
            verification = "disconnected";
        } else if (!operation.isEmpty()) {
            return false;
        }
        if (!validVerification(step.value("verification"), verification)) {
            return false;
        }
        for (auto field = step.begin(); field != step.end(); ++field) {
            const auto key = field.key();
            const auto value = field.value();
            if (key == "browserState") {
                if (operation != "stage-gold" || !validBrowserState(value)) {
                    return false;
                }
            } else if (key == "browserLaunch") {
                if (!operation.isEmpty() || !validBrowserLaunch(value)) {
                    return false;
                }
            } else if (key == "action") {
                const auto action = value.toObject();
                if (!value.isObject() || action.size() != 2 ||
                    action.value("label").toString().trimmed().isEmpty() ||
                    action.value("surface").toString().trimmed().isEmpty()) {
                    return false;
                }
            } else if (!validStepField(key, value, false)) {
                return false;
            }
        }
    }
    return staged >= 0 && ejected > staged;
}

} // namespace

bool CatalogData::validDocument(const QString &name, const QJsonObject &data)
{
    if (name.startsWith("recipes/unlocks/")) {
        return validDeviceRecipe(name, data);
    }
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
    const bool apps = name == "app-catalog.json";
    const auto entries = data.value(apps ? "apps" : "methods");
    if (!entries.isArray()) {
        return false;
    }
    QSet<QString> ids;
    for (const auto &item : entries.toArray()) {
        const auto row = item.toObject();
        const auto id = row.value("id").toString();
        if (!validId(id) || ids.contains(id) || row.value("name").toString().isEmpty() ||
            !(apps ? validApp(row) : validMethod(row))) {
            return false;
        }
        ids.insert(id);
    }
    return true;
}
