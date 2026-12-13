#ifndef OXYGEN_OPKGINDEX_H
#define OXYGEN_OPKGINDEX_H

#include <QByteArray>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

#include <functional>
#include <optional>

class QNetworkAccessManager;
class QNetworkReply;

namespace OpkgIndex
{
struct Package {
    QString name, version, architecture, section, description;
    QString filename, digest;
    qint64 size = 0;
    bool validDownload() const;
};

inline constexpr char defaultFeedUrl[] = "https://katadelos.github.io/eink-opkg-beta/";
inline constexpr qsizetype sizeLimit = 16LL * 1024 * 1024;

bool validPackageName(const QString &name);
QUrl feedRoot(const QString &address);
// An "all" package belongs to the platform index which actually lists it.
QList<Package> parse(const QByteArray &data,
                     const QString &platform,
                     QString &error,
                     QByteArray *filteredIndex = nullptr);

struct Inventory {
    QStringList installed, essential;
    QVariantMap requiredBy;
};

std::optional<Inventory> installedInventory(const QByteArray &status);

using Fetched = std::function<void(QNetworkReply *, QByteArray, QString)>;
void fetch(QNetworkAccessManager &network,
           QObject *receiver,
           QPointer<QNetworkReply> &active,
           const QUrl &root,
           const QString &platform,
           Fetched done,
           const QByteArray &etag = {});
} // namespace OpkgIndex

#endif
