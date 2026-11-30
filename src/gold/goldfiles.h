#ifndef OXYGEN_GOLDFILES_H
#define OXYGEN_GOLDFILES_H

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

// Shared local bundle/pairing file rules. Device paths are validated separately.
namespace GoldFiles
{
inline constexpr QLatin1StringView DesktopRecord("desktop.json");
inline constexpr QLatin1StringView PairingRecord("oxygen.json");
inline constexpr QLatin1StringView Manifest("manifest.json");
inline constexpr QLatin1StringView SdkArchive("bundle.tar.gz");
inline constexpr QLatin1StringView SdkPackageList("extra-packages.list");
inline constexpr QLatin1StringView PrivateKey("client");
inline constexpr QLatin1StringView PublicKey("client.pub");
inline constexpr QLatin1StringView KnownHosts("known_hosts");
inline constexpr QLatin1StringView PendingHosts("pending_hosts");
inline constexpr qint64 MaxHostFileBytes = 16LL * 1024;

inline bool validSession(const QString &session)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[0-9a-f]{32}\\z"));
    return pattern.match(session).hasMatch();
}

inline bool relativePath(const QString &path)
{
    return !path.isEmpty() && !path.contains(QChar::Null) && !path.contains('\\') &&
           !QDir::isAbsolutePath(path) && QDir::cleanPath(path) == path && path != "." &&
           path != ".." && !path.startsWith("../");
}

inline QJsonObject readObject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024LL * 1024) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

} // namespace GoldFiles

#endif
