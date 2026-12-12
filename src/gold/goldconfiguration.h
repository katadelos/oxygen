#ifndef OXYGEN_GOLDCONFIGURATION_H
#define OXYGEN_GOLDCONFIGURATION_H

#include "bundledownload.h"

#include <QJsonObject>
#include <QStringList>

struct GoldConfiguration {
    QString platform, sharedDirectory, unlockDirectory;
    QJsonObject manifest;
    QString upstream;
    QStringList packages;

    static GoldConfiguration load(const BundleDownload::Result &bundle);
};

#endif
