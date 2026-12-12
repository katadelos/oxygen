#ifndef OXYGEN_BUNDLEDOWNLOAD_H
#define OXYGEN_BUNDLEDOWNLOAD_H

#include <QString>
#include <QTemporaryDir>

#include <functional>
#include <memory>

struct SetupRequest;

namespace BundleDownload
{
using Fetch = std::function<void(const QString &url, const QString &path, qint64 limit)>;
using Progress = std::function<void(const QString &message)>;

QString urlError(const QString &address);

struct Result {
    std::unique_ptr<QTemporaryDir> root;
    QString platform, shared, unlock;
};

// Downloads verified ZIPs into app data and extracts the selected files for one setup.
Result prepare(const SetupRequest &request,
               const QString &dataRoot,
               const Fetch &fetch,
               const Progress &progress);
} // namespace BundleDownload

#endif
