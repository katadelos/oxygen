#include "unlockcatalog.h"

#include "catalogdata.h"

#include <QCoreApplication>
#include <QHash>
#include <QRegularExpression>
#include <QVersionNumber>

#include <algorithm>

namespace
{
QString translated(const char *text)
{
    return QCoreApplication::translate("UnlockCatalog", text);
}

int compareVersions(const QString &a, const QString &b)
{
    return QVersionNumber::compare(QVersionNumber::fromString(a).normalized(),
                                   QVersionNumber::fromString(b).normalized());
}

QString releaseFirmware(const QString &model)
{
    // Lower bounds from static/models_json_generator.py in the same docs snapshot.
    // PW3 includes multiple variants; use the earliest release. KT4 is documented
    // only as 5.1x.y, so 5.10 is a conservative family lower bound.
    static const QHash<QString, QString> releases{
        {"K4", "4.0"},      {"K4B", "4.1.0"},    {"PW", "5.2.0"},    {"PW2", "5.4.0"},
        {"PW3", "5.6.1"},   {"PW4", "5.10.0.1"}, {"PW5", "5.14.0"},  {"PW6", "5.17.0"},
        {"KT2", "5.5.0"},   {"KT3", "5.8.0"},    {"KT4", "5.10"},    {"KT5", "5.15.0"},
        {"KT6", "5.16.20"}, {"KV", "5.5.0"},     {"KOA", "5.7.1.1"}, {"KOA2", "5.9.0.6"},
        {"KOA3", "5.12.0"}, {"KS", "5.16.0"},    {"KS2", "5.17.0"},  {"CS", "5.18.0"}};
    return releases.value(model);
}
} // namespace

bool UnlockCatalog::firmwareValid(const QString &firmware)
{
    static const QRegularExpression pattern(QStringLiteral("^[1-9][0-9]?(\\.[0-9]{1,2}){1,5}$"));
    return pattern.match(firmware).hasMatch();
}

QJsonArray UnlockCatalog::methods()
{
    return CatalogData::document(QStringLiteral("unlock-methods.json")).value("methods").toArray();
}

bool UnlockCatalog::supportsModel(const QString &model)
{
    if (releaseFirmware(model).isEmpty()) {
        return false;
    }
    for (const auto &entry : methods()) {
        const auto method = entry.toObject();
        if (!method.value("enabled").toBool(true)) {
            continue;
        }
        for (const auto &rule : method.value("matches").toArray()) {
            if (rule.toObject().value("models").toArray().contains(model)) {
                return true;
            }
        }
    }
    return false;
}

QString UnlockCatalog::minimumMtpFirmware(const QString &model)
{
    const auto release = releaseFirmware(model);
    if (release.isEmpty()) {
        return {};
    }
    // The 2022 Scribe introduced stock Kindle MTP in 5.16.3. Apply this
    // lower bound when MTP is observed; later models have their own release floor.
    const auto firstMtp = QStringLiteral("5.16.3");
    return compareVersions(release, firstMtp) > 0 ? release : firstMtp;
}

QString UnlockCatalog::mtpFirmwareError(const QString &model, const QString &firmware)
{
    const QString minimum = minimumMtpFirmware(model);
    if (minimum.isEmpty() || !supportsModel(model)) {
        return translated("Firmware entry is unavailable for this Kindle.");
    }
    if (!firmwareValid(firmware)) {
        return translated("Enter the full version shown in Device Info, for example 5.17.1.");
    }
    if (compareVersions(firmware, minimum) < 0) {
        return translated("Version %1 is the minimum for this Kindle over MTP. Check the version in Device Info.")
            .arg(minimum);
    }
    return {};
}

bool UnlockCatalog::matches(const QJsonObject &candidate,
                            const QString &model,
                            const QString &firmware)
{
    if (candidate.contains("enabled") && !candidate.value("enabled").toBool()) {
        return false;
    }
    // kittykat supports only the final firmware for the original Paperwhite.
    if (model == "PW" && firmware != "5.6.1.1") {
        return false;
    }
    const QString released = releaseFirmware(model);
    if (!firmwareValid(firmware) || released.isEmpty() || compareVersions(firmware, released) < 0) {
        return false;
    }
    const auto rules = candidate.value("matches").toArray();
    return std::any_of(rules.cbegin(), rules.cend(), [&](const auto &entry) {
        const auto rule = entry.toObject();
        if (!rule.value("models").toArray().contains(model) ||
            rule.value("denied").toArray().contains(firmware)) {
            return false;
        }
        if (rule.contains("versions")) {
            return rule.value("versions").toArray().contains(firmware);
        }
        return rule.value("accepted").toArray().contains(firmware) ||
               (compareVersions(firmware, rule.value("minimum").toString()) >= 0 &&
                (!rule.contains("maximum") ||
                 compareVersions(firmware, rule.value("maximum").toString()) <= 0));
    });
}

namespace
{
struct MatchingMethods {
    QList<QJsonObject> available;
    QJsonObject preferred;
};

MatchingMethods matchingMethods(const QString &model, const QString &firmware)
{
    MatchingMethods result;
    int priority = -1;
    for (const auto &entry : UnlockCatalog::methods()) {
        const auto candidate = entry.toObject();
        if (!UnlockCatalog::matches(candidate, model, firmware)) {
            continue;
        }
        result.available.append(candidate);
        const int rank = candidate.value("automaticPriority").toInt();
        if (rank > priority) {
            result.preferred = candidate;
            priority = rank;
        }
    }
    return result;
}
} // namespace

QJsonObject UnlockCatalog::select(const Selection &selection)
{
    const auto matches = matchingMethods(selection.model, selection.firmware);
    if (!selection.selected.isEmpty()) {
        for (const auto &method : matches.available) {
            if (method.value("id") == selection.selected) {
                return method;
            }
        }
    }
    return matches.preferred;
}

QVariantList UnlockCatalog::choices(const QString &model, const QString &firmware)
{
    const auto matches = matchingMethods(model, firmware);
    const auto automatic = matches.preferred.value("name").toString();
    QVariantList result{QVariantMap{
        {"id", ""},
        {"name", translated("Automatic")},
        {"detail",
         automatic.isEmpty()
             ? translated("Choose a supported model and firmware to see the available methods.")
             : translated("Recommended: %1.").arg(automatic)},
        {"resetsDevice", false}}};
    for (const auto &method : matches.available) {
        const auto detail = method.value("detail").toString().toUtf8();
        result.append(
            QVariantMap{{"id", method.value("id").toString()},
                        {"name", method.value("name").toString()},
                        {"detail", QCoreApplication::translate("UnlockMethod", detail.constData())},
                        {"resetsDevice", method.value("resetsDevice").toBool()}});
    }
    return result;
}

QString UnlockCatalog::otaStatus(const QString &model)
{
    const auto models =
        CatalogData::document(QStringLiteral("ota-support.json")).value("models").toObject();
    return models.value(model).toObject().value("status").toString("unknown");
}

UnlockCatalog::Compatibility
UnlockCatalog::compatibility(const QString &model, const QString &firmware, bool compatible)
{
    if (model == "UNKNOWN") {
        return {translated("Device details needed"),
                translated("This serial code belongs to a Kindle, but its exact model has not been "
                           "identified. Oxygen cannot choose an unlock method yet.")};
    }
    if (model.isEmpty() || firmware.isEmpty()) {
        return {translated("Device details needed"),
                translated("Choose your model and enter the exact firmware from Settings → Device "
                           "Options → Device Info.")};
    }
    if (!firmwareValid(firmware)) {
        return {translated("Check the firmware version"),
                translated("Enter the complete dotted version, for example 5.12.2.2. Do not enter "
                           "the serial number or build number.")};
    }
    if ((model == "K4" || model == "K4B") && firmware != "4.1.4") {
        return {translated("Update your Kindle"),
                translated("Kindle 4 setup requires firmware 4.1.4. Update your Kindle to 4.1.4 "
                           "before continuing.")};
    }
    const auto release = releaseFirmware(model);
    if (!release.isEmpty() && compareVersions(firmware, release) < 0) {
        return {translated("Check the model and firmware"),
                translated("This firmware does not match the selected model. Check the version in "
                           "Settings → Device Options → Device Info.")};
    }
    if (compatible) {
        return {translated("Ready to set up"),
                translated("Oxygen can prepare this model and firmware.")};
    }
    return {translated("Not supported yet"),
            translated("Oxygen does not support this model and firmware yet. Keep this firmware "
                       "version to preserve future unlock options.")};
}
