#ifndef OXYGEN_GOLDFILES_H
#define OXYGEN_GOLDFILES_H

#include "agentstatus.h"

#include <QFile>
#include <QJsonArray>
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

inline QString recordSession(const QJsonObject &record)
{
    const auto session = record.value("session").toString();
    return record.value("schema").toInt() == 1 && validSession(session) ? session : QString{};
}

inline QByteArray pairingRecord(const QString &session, const QByteArray &key)
{
    const QJsonObject record{
        {"schema", 1}, {"session", session}, {"publicKey", QString::fromUtf8(key)}};
    return QJsonDocument(record).toJson();
}

inline QByteArray desktopRecord(const AgentStatus &agent, const QString &upstream)
{
    const QJsonObject record{{"schema", 1},
                             {"session", agent.session},
                             {"deviceIdentity", agent.deviceIdentity},
                             {"method", agent.method},
                             {"model", agent.model},
                             {"firmware", agent.firmware},
                             {"platform", agent.platform},
                             {"upstreamUrl", upstream},
                             {"setupComplete", agent.setupComplete},
                             {"requestedApps", QJsonArray::fromStringList(agent.requestedApps)}};
    return QJsonDocument(record).toJson();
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
