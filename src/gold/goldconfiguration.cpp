#include "goldconfiguration.h"

#include "agentclient.h"
#include "bundlecatalog.h"
#include "goldfiles.h"
#include "storage/storageaccess.h"

#include <QJsonArray>
#include <QUrl>

GoldConfiguration::SetupFeed GoldConfiguration::setupFeed(const SetupRequest &request,
                                                          const QString &bundleRoot)
{
    const auto catalog = BundleCatalog::load(bundleRoot);
    QString error;
    const auto rule =
        BundleCatalog::match(catalog, request.method, request.model, request.firmware, error);
    if (!error.isEmpty()) {
        throw StorageFailure{error};
    }

    SetupFeed feed;
    feed.platform = rule.value("platform").toString();
    const auto abi = rule.value("abi").toString(feed.platform);
    const auto relative = catalog.value("abis").toObject().value(abi).toString();
    QString path = QFileInfo(bundleRoot).canonicalFilePath();
    if (feed.platform.isEmpty() || path.isEmpty() || QFileInfo(bundleRoot).isSymLink() ||
        !GoldFiles::relativePath(relative)) {
        throw StorageFailure{AgentClient::tr("Invalid shared bundle directory.")};
    }
    for (const auto &part : (relative + "/manifest.json").split('/')) {
        path += '/' + part;
        if (QFileInfo(path).isSymLink()) {
            throw StorageFailure{AgentClient::tr("Symbolic links are not allowed.")};
        }
    }

    const auto opkg = GoldFiles::readObject(path).value("opkg").toObject();
    feed.upstream = opkg.value("upstreamUrl").toString();
    const QUrl url(feed.upstream, QUrl::StrictMode);
    if ((url.scheme() != "http" && url.scheme() != "https") || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() ||
        !feed.upstream.endsWith('/')) {
        throw StorageFailure{AgentClient::tr("Invalid package feed URL.")};
    }
    for (const auto &value : opkg.value("downloads").toArray()) {
        if (value.isString()) {
            feed.packages.append(value.toString());
        }
    }
    if (feed.packages.isEmpty()) {
        throw StorageFailure{AgentClient::tr("The shared system has no SDK package downloads.")};
    }
    return feed;
}
