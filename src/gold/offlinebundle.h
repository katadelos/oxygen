#ifndef OXYGEN_OFFLINEBUNDLE_H
#define OXYGEN_OFFLINEBUNDLE_H

#include "agentstatus.h"

#include <QJsonObject>
#include <QString>

// Validated local inputs for a setup attempt; loading performs no device writes.
struct OfflineBundle {
    QString platform;
    QString unlockDirectory;
    QJsonObject manifest;
    QList<StagedFile> files;
    QStringList expectedPackages;
    QString error;

    static OfflineBundle load(const QString &method,
                              const QString &model,
                              const QString &firmware,
                              const QString &bundleRoot,
                              const QString &sdkDirectory);
};

#endif
