#include "catalogdata.h"

#include "devices/kindleusb.h"
#include "unlockcatalog.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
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
    static const QStringList text{"id", "title", "body", "help", "buttonLabel", "operation"};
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

bool validPrompts(const QJsonObject &data)
{
    const auto prompts = data.value("prompts").toObject();
    if (data.size() != 1 || prompts.isEmpty()) {
        return false;
    }
    for (auto it = prompts.begin(); it != prompts.end(); ++it) {
        const auto text = it.value().toObject();
        if (!validId(it.key()) || !text.contains("title")) {
            return false;
        }
        for (auto field = text.begin(); field != text.end(); ++field) {
            if ((field.key() != "title" && field.key() != "body") ||
                field.value().toString().isEmpty()) {
                return false;
            }
        }
    }

    // Bundled device steps own their prompt references and may provide their own body.
    const QDir directory(":/recipes/unlocks");
    const auto files = directory.entryList({"*.json"}, QDir::Files);
    for (const auto &name : files) {
        QFile file(directory.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            return false;
        }
        const auto recipe = QJsonDocument::fromJson(file.readAll()).object();
        const auto steps = recipe.value("steps").toArray();
        if (steps.isEmpty()) {
            return false;
        }
        for (const auto &item : steps) {
            const auto step = item.toObject();
            if (step.contains("prompt")) {
                const auto prompt = prompts.value(step.value("prompt").toString()).toObject();
                const auto body = step.contains("body") ? step.value("body") : prompt.value("body");
                if (prompt.isEmpty() || body.toString().isEmpty()) {
                    return false;
                }
            }
        }
    }
    return !files.isEmpty();
}

} // namespace

bool CatalogData::validDocument(const QString &name, const QJsonObject &data)
{
    if (name == "recipes/device-prompts.json") {
        return validPrompts(data);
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
