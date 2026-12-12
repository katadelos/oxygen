#include "goldconfiguration.h"

#include "agentclient.h"
#include "goldfiles.h"
#include "storage/storageaccess.h"

#include <QJsonArray>
#include <QUrl>

namespace
{
QString bundleDirectory(const QString &root, const QString &relative)
{
    if (root.isEmpty() || !GoldFiles::relativePath(relative)) {
        throw StorageFailure{AgentClient::tr("Invalid shared bundle directory.")};
    }
    QString path = root;
    for (const auto &part : relative.split('/')) {
        path += '/' + part;
        if (QFileInfo(path).isSymLink()) {
            throw StorageFailure{AgentClient::tr("Symbolic links are not allowed.")};
        }
    }
    const QFileInfo directory(path);
    if (!directory.isDir() || !directory.canonicalFilePath().startsWith(root + '/')) {
        throw StorageFailure{AgentClient::tr("The shared system or unlock directory is invalid.")};
    }
    return path;
}
} // namespace

GoldConfiguration GoldConfiguration::load(const BundleDownload::Result &bundle)
{
    const QFileInfo root(bundle.root->path());
    if (root.isSymLink() || bundle.platform.isEmpty()) {
        throw StorageFailure{AgentClient::tr("Invalid shared bundle directory.")};
    }
    GoldConfiguration config;
    config.platform = bundle.platform;
    config.sharedDirectory = bundleDirectory(root.canonicalFilePath(), bundle.shared);
    config.unlockDirectory = bundleDirectory(root.canonicalFilePath(), bundle.unlock);
    const auto path = config.sharedDirectory + "/manifest.json";
    if (QFileInfo(path).isSymLink()) {
        throw StorageFailure{AgentClient::tr("Symbolic links are not allowed.")};
    }
    config.manifest = GoldFiles::readObject(path);
    const auto opkg = config.manifest.value("opkg").toObject();
    config.upstream = opkg.value("upstreamUrl").toString();
    const QUrl url(config.upstream, QUrl::StrictMode);
    if ((url.scheme() != "http" && url.scheme() != "https") || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment() ||
        !config.upstream.endsWith('/')) {
        throw StorageFailure{AgentClient::tr("Invalid package feed URL.")};
    }
    for (const auto &value : opkg.value("downloads").toArray()) {
        if (value.isString()) {
            config.packages.append(value.toString());
        }
    }
    if (config.packages.isEmpty()) {
        throw StorageFailure{AgentClient::tr("The shared system has no SDK package downloads.")};
    }
    return config;
}
