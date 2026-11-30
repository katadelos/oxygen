#include "offlinebundle.h"

#include "agentclient.h"
#include "appcatalog.h"
#include "bundlecatalog.h"
#include "devices/kindleusb.h"
#include "goldfiles.h"

#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace
{

QString catalogPath(const QString &canonicalRoot, const QString &relative)
{
    if (canonicalRoot.isEmpty() || !GoldFiles::relativePath(relative)) {
        return QString();
    }
    QString current = canonicalRoot;
    for (const auto &part : relative.split('/')) {
        current += '/' + part;
        if (QFileInfo(current).isSymLink()) {
            return QString();
        }
    }
    return QFileInfo(current).canonicalFilePath().startsWith(canonicalRoot + '/') ? current
                                                                                  : QString();
}

class BundleBuilder
{
  public:
    BundleBuilder(
        QString method, QString model, QString firmware, QString bundleRoot, QString sdkDirectory)
        : m_method(std::move(method)), m_model(std::move(model)), m_firmware(std::move(firmware)),
          m_bundleRoot(std::move(bundleRoot)), m_sdkDirectory(std::move(sdkDirectory))
    {
    }

    OfflineBundle build()
    {
        if (!locateInputs() || !validateManifest() || !validateRequiredFiles() ||
            !collectFiles(m_shared) || !collectFiles(m_plan.unlockDirectory) || !collectSdk()) {
            return m_plan;
        }
        if (!m_hasUnlockFiles || m_plan.files.isEmpty()) {
            reject(AgentClient::tr("The selected unlock directory is empty."));
            return m_plan;
        }
        const auto cleanup =
            GoldFiles::readObject(m_plan.unlockDirectory + "/gold/cleanup.json").value("paths");
        if (!cleanup.isArray() || cleanup.toArray().isEmpty()) {
            reject(AgentClient::tr("The unlock files have no cleanup inventory."));
            return m_plan;
        }
        m_manifest["cleanup"] = cleanup;
        m_manifest["unlockRoute"] = m_method;
        m_plan.manifest = m_manifest;
        QStringList orderedDirectories = m_directories.values();
        orderedDirectories.sort();
        m_plan.files.first().directories = orderedDirectories;
        return m_plan;
    }

  private:
    void reject(const QString &message) { m_plan.error = message; }

    bool locateInputs()
    {
        const auto catalog = BundleCatalog::load(m_bundleRoot);
        QString ruleError;
        const auto selected =
            BundleCatalog::match(catalog, m_method, m_model, m_firmware, ruleError);
        if (!ruleError.isEmpty()) {
            reject(ruleError);
            return false;
        }
        const QString canonicalRoot = QFileInfo(m_bundleRoot).canonicalFilePath();
        m_plan.platform = selected.value("platform").toString();
        const QString abi = selected.value("abi").toString(m_plan.platform);
        m_shared =
            catalogPath(canonicalRoot, catalog.value("abis").toObject().value(abi).toString());
        m_plan.unlockDirectory = catalogPath(canonicalRoot, selected.value("directory").toString());
        if (QFileInfo(m_bundleRoot).isSymLink() || m_shared.isEmpty() ||
            m_plan.unlockDirectory.isEmpty() || !QFileInfo(m_shared).isDir() ||
            !QFileInfo(m_plan.unlockDirectory).isDir()) {
            reject(AgentClient::tr("The shared system or unlock directory is invalid."));
            return false;
        }
        return true;
    }

    bool validateManifest()
    {
        m_manifest = GoldFiles::readObject(m_shared + "/manifest.json");
        if (m_plan.platform.isEmpty() ||
            m_plan.platform != AppCatalog::platformForDevice(m_model, m_firmware) ||
            m_manifest.value("schema").toDouble() != 1 || m_manifest.contains("unlockRoute") ||
            m_manifest.value("platform").toString() != m_plan.platform) {
            reject(AgentClient::tr(
                "The shared system manifest has the wrong device architecture or includes an "
                "unlock route."));
            return false;
        }
        const auto opkg = m_manifest.value("opkg").toObject();
        const auto packages = opkg.value("packages").toArray();
        if (opkg.value("bundle").toString() != "sdk") {
            reject(AgentClient::tr("The shared system does not contain an offline SDK."));
            return false;
        }
        for (const auto &package : packages) {
            if (!package.isString() || package.toString().isEmpty()) {
                reject(AgentClient::tr("The shared system has an invalid package list."));
                return false;
            }
            m_plan.expectedPackages.append(package.toString());
        }
        const QStringList required{"opkg", "supernet", "usbnet-autoip", "udhcpd"};
        if (!std::all_of(required.cbegin(), required.cend(), [this](const QString &package) {
                return m_plan.expectedPackages.contains(package);
            })) {
            reject(AgentClient::tr("The shared system is missing a required setup package."));
            return false;
        }
        return true;
    }

    bool validateRequiredFiles()
    {
        QStringList requiredFiles{"entry.sh", "sdk/install"};
        // Touch and the original Paperwhite share kindle5, but not K4's Java shell.
        const bool k4 = m_model == "K4" || m_model == "K4B";
        if (m_manifest.value("integration").toString() != (k4 ? "kindle4" : "oxide")) {
            reject(AgentClient::tr("The shared system has the wrong shell integration."));
            return false;
        }
        if (m_method == "spidercat") {
            requiredFiles.append("unlocks/jb.so");
        }
        if (!validatePayloadFiles(requiredFiles)) {
            return false;
        }
        const auto missing =
            std::find_if(requiredFiles.cbegin(), requiredFiles.cend(), [this](const QString &file) {
                const QFileInfo info(m_shared + '/' + file);
                return !GoldFiles::relativePath(file) || !info.isFile() || info.isSymLink() ||
                       !info.isReadable() || info.size() <= 0 ||
                       !info.canonicalFilePath().startsWith(m_shared + '/');
            });
        if (missing != requiredFiles.cend()) {
            reject(
                AgentClient::tr("The shared system is missing a required file: %1").arg(*missing));
            return false;
        }
        return true;
    }

    bool validatePayloadFiles(QStringList &requiredFiles)
    {
        const auto payloadFiles = m_manifest.value("files").toArray();
        if (payloadFiles.isEmpty()) {
            reject(AgentClient::tr("The shared system has no native payload files."));
            return false;
        }
        QSet<QString> payloadDestinations;
        for (const auto &file : payloadFiles) {
            const auto destination = file.toObject().value("destination").toString();
            const auto mode = file.toObject().value("mode").toDouble();
            if (!GoldFiles::relativePath(destination) ||
                (!destination.startsWith("bin/") && !destination.startsWith("lib/") &&
                 !destination.startsWith("share/")) ||
                (mode != 0644 && mode != 0755) || payloadDestinations.contains(destination)) {
                reject(
                    AgentClient::tr("The native payload has an invalid or duplicate destination."));
                return false;
            }
            payloadDestinations.insert(destination);
            requiredFiles.append(file.toObject().value("source").toString());
        }
        return true;
    }

    bool collectFiles(const QString &source)
    {
        QDirIterator files(source,
                           QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString filename = files.next();
            const auto info = files.fileInfo();
            if (info.isSymLink() || (!info.isFile() && !info.isDir())) {
                reject(
                    AgentClient::tr("Offline inputs must contain regular files and directories."));
                return false;
            }
            const QString relative = QDir(source).relativeFilePath(filename);
            if ((source == m_shared && relative == "manifest.json") ||
                (source == m_plan.unlockDirectory && relative == "gold/cleanup.json")) {
                continue;
            }
            const QString destination = (source == m_shared ? "gold/" : "") + relative;
            if (!GoldFiles::relativePath(destination) || m_destinations.contains(destination) ||
                (!info.isDir() && m_directories.contains(destination))) {
                reject(AgentClient::tr("The offline inputs have a conflicting destination: %1")
                           .arg(destination));
                return false;
            }
            if (info.isDir()) {
                m_directories.insert(destination);
                continue;
            }
            if (source == m_plan.unlockDirectory) {
                m_hasUnlockFiles = true;
            }
            m_destinations.insert(destination);
            m_plan.files.append({filename, source, destination, info.size() == 0, true, {}});
        }
        return true;
    }

    bool collectSdk()
    {
        const QFileInfo root(m_sdkDirectory);
        if (!root.isDir() || root.isSymLink()) {
            reject(AgentClient::tr("The SDK downloads are missing."));
            return false;
        }
        const auto files = QDir(m_sdkDirectory).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
        bool hasArchive = false;
        bool hasPackageList = false;
        for (const auto &info : files) {
            const auto name = info.fileName();
            if (info.isSymLink() || !info.isFile() || info.size() <= 0 ||
                (!name.endsWith(".ipk") && name != GoldFiles::SdkArchive &&
                 name != GoldFiles::SdkPackageList)) {
                reject(AgentClient::tr("The SDK downloads contain an invalid file."));
                return false;
            }
            hasArchive |= name == GoldFiles::SdkArchive;
            hasPackageList |= name == GoldFiles::SdkPackageList;
            const auto destination = "gold/sdk/" + name;
            if (m_destinations.contains(destination)) {
                reject(AgentClient::tr("The SDK downloads conflict with the shared bundle."));
                return false;
            }
            m_destinations.insert(destination);
            m_plan.files.append({info.filePath(), m_sdkDirectory, destination, false, true, {}});
        }
        if (!hasArchive || !hasPackageList) {
            reject(AgentClient::tr("The SDK downloads are incomplete."));
            return false;
        }
        return true;
    }

    QString m_method, m_model, m_firmware, m_bundleRoot, m_sdkDirectory;
    OfflineBundle m_plan;
    QString m_shared;
    QJsonObject m_manifest;
    QSet<QString> m_destinations{"gold/manifest.json", KindleStorageMetadata::pairingFile};
    QSet<QString> m_directories{"gold"};
    bool m_hasUnlockFiles = false;
};
} // namespace

OfflineBundle OfflineBundle::load(const QString &method,
                                  const QString &model,
                                  const QString &firmware,
                                  const QString &bundleRoot,
                                  const QString &sdkDirectory)
{
    return BundleBuilder(method, model, firmware, bundleRoot, sdkDirectory).build();
}
