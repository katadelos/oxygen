#ifndef OXYGEN_OFFLINEBUNDLE_H
#define OXYGEN_OFFLINEBUNDLE_H

#include "agentstatus.h"

#include <QJsonObject>
#include <QString>

struct GoldConfiguration;

struct OfflineBundle {
    QJsonObject manifest;
    StagedPayload payload;
    QStringList expectedPackages;

    static OfflineBundle
    load(const SetupRequest &request, const GoldConfiguration &config, const QString &sdkDirectory);
};

#endif
