#ifndef OXYGEN_APPCATALOG_H
#define OXYGEN_APPCATALOG_H

#include <QList>
#include <QStringList>

namespace AppCatalog
{
inline constexpr QLatin1StringView KOReaderId("koreader");
inline constexpr QLatin1StringView Kindle5("kindle5");
inline constexpr QLatin1StringView KindlePW2("kindlepw2");
inline constexpr QLatin1StringView KindleHF("kindlehf");

struct App {
    QString id, name, description, category, glyph;
    QString minimumFirmware;
    QStringList platforms;

    QString unavailableReason(const QString &model, const QString &firmware) const;
};

const QList<App> &entries();
const App *find(const QString &id);
bool isSupportedPlatform(const QString &platform);
QString platformForDevice(const QString &model, const QString &firmware);
QStringList packages(const QStringList &apps);
} // namespace AppCatalog

#endif
