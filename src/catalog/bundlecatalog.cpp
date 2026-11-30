#include "bundlecatalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QVersionNumber>

QJsonObject BundleCatalog::load(const QString &directory)
{
    QFile file(QDir(directory).filePath("catalog.json"));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024LL * 1024) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool BundleCatalog::valid(const QJsonObject &catalog)
{
    return catalog.value("schema").toDouble() == 3 && catalog.value("abis").isObject() &&
           catalog.value("unlocks").isArray() && catalog.value("archives").isObject();
}

QJsonObject BundleCatalog::match(const QJsonObject &catalog,
                                 const QString &method,
                                 const QString &model,
                                 const QString &firmware,
                                 QString &error)
{
    error.clear();
    if (!valid(catalog)) {
        error = QCoreApplication::translate("AgentClient", "The bundle server catalog is invalid.");
        return {};
    }
    QJsonObject selected;
    const auto version = QVersionNumber::fromString(firmware);
    for (const auto &value : catalog.value("unlocks").toArray()) {
        const auto entry = value.toObject();
        if (entry.value("method").toString() != method ||
            !entry.value("models").toArray().contains(model)) {
            continue;
        }
        if (entry.contains("firmwares") && !entry.value("firmwares").toArray().contains(firmware)) {
            continue;
        }
        if (entry.value("deniedFirmwares").toArray().contains(firmware)) {
            continue;
        }
        if (entry.contains("minimumFirmware") &&
            version < QVersionNumber::fromString(entry.value("minimumFirmware").toString())) {
            continue;
        }
        if (entry.contains("maximumFirmware") &&
            version > QVersionNumber::fromString(entry.value("maximumFirmware").toString())) {
            continue;
        }
        if (!selected.isEmpty()) {
            error = QCoreApplication::translate("AgentClient",
                                                "More than one unlock rule matches this Kindle.");
            return {};
        }
        selected = entry;
    }
    if (selected.isEmpty()) {
        error = QCoreApplication::translate(
            "AgentClient", "The bundle server has no setup files for this Kindle’s unlock method.");
    }
    return selected;
}
