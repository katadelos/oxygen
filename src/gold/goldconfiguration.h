#ifndef OXYGEN_GOLDCONFIGURATION_H
#define OXYGEN_GOLDCONFIGURATION_H

#include <QStringList>

struct SetupRequest;

namespace GoldConfiguration
{
struct SetupFeed {
    QString platform, upstream;
    QStringList packages;
};

SetupFeed setupFeed(const SetupRequest &request, const QString &bundleRoot);
} // namespace GoldConfiguration

#endif
