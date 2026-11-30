#include "appcatalog.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVersionNumber>

const QList<AppCatalog::App> &AppCatalog::entries()
{
    static const auto catalogue = [] {
        QList<App> apps;
        QFile file(":/data/app-catalog.json");
        if (!file.open(QIODevice::ReadOnly)) {
            return apps;
        }
        const auto data = QJsonDocument::fromJson(file.readAll()).object();
        for (const auto &entry : data.value("apps").toArray()) {
            const auto app = entry.toObject();
            apps.append({app.value("id").toString(),
                         app.value("name").toString(),
                         app.value("description").toString(),
                         app.value("category").toString(),
                         app.value("glyph").toString(),
                         app.value("minFirmware").toString(),
                         app.value("platforms").toVariant().toStringList()});
        }
        return apps;
    }();
    return catalogue;
}

const AppCatalog::App *AppCatalog::find(const QString &id)
{
    for (const auto &app : entries()) {
        if (app.id == id) {
            return &app;
        }
    }
    return nullptr;
}

bool AppCatalog::isSupportedPlatform(const QString &platform)
{
    return platform == Kindle5 || platform == KindlePW2 || platform == KindleHF;
}

QString AppCatalog::platformForDevice(const QString &model, const QString &firmware)
{
    if (model == "K4" || model == "K4B" || model == "KT" || model == "PW") {
        return Kindle5;
    }
    static const QStringList models{"PW2",
                                    "KT2",
                                    "PW3",
                                    "KV",
                                    "KOA",
                                    "KT3",
                                    "KOA2",
                                    "PW4",
                                    "KT4",
                                    "KOA3",
                                    "PW5",
                                    "KT5",
                                    "KS",
                                    "KT6",
                                    "PW6",
                                    "KS2",
                                    "CS"};
    if (!models.contains(model) || firmware.isEmpty()) {
        return {};
    }
    return QVersionNumber::fromString(firmware) >= QVersionNumber(5, 16, 3) ? KindleHF : KindlePW2;
}

QString AppCatalog::App::unavailableReason(const QString &model, const QString &firmware) const
{
    if (!minimumFirmware.isEmpty() && !firmware.isEmpty() &&
        QVersionNumber::fromString(firmware) < QVersionNumber::fromString(minimumFirmware)) {
        return QCoreApplication::translate("AppCatalog", "Requires Kindle firmware %1 or later.")
            .arg(minimumFirmware);
    }
    const auto platform = platformForDevice(model, firmware);
    if ((!model.isEmpty() && model != "UNKNOWN" && platform.isEmpty() && !firmware.isEmpty()) ||
        (!platform.isEmpty() && !platforms.contains(platform))) {
        return QCoreApplication::translate("AppCatalog", "Not available for this Kindle.");
    }
    return {};
}

QStringList AppCatalog::packages(const QStringList &apps)
{
    QStringList result;
    for (const auto &app : apps) {
        if (app != KOReaderId && find(app) && !result.contains(app)) {
            result.append(app);
        }
    }
    return result;
}
