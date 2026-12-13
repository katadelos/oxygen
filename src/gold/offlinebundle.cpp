#include "offlinebundle.h"

#include "agentclient.h"
#include "appcatalog.h"
#include "devices/kindleusb.h"
#include "goldconfiguration.h"
#include "goldfiles.h"
#include "storage/storageaccess.h"
#include "storage/storagepath.h"

#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QSet>

namespace
{

class BundleBuilder
{
  public:
    BundleBuilder(const SetupRequest &request, const GoldConfiguration &config)
        : m_request(request), m_config(config)
    {
    }

    OfflineBundle build(const QString &sdkDirectory)
    {
        validateManifest();
        validateRequiredFiles();
        collectFiles(m_config.sharedDirectory, "gold/", "manifest.json");
        const auto sharedFiles = m_plan.payload.files.size();
        collectFiles(m_config.unlockDirectory, {}, "gold/cleanup.json");
        if (m_plan.payload.files.size() == sharedFiles) {
            throw StorageFailure{AgentClient::tr("The selected unlock directory is empty.")};
        }
        collectSdk(sdkDirectory);
        const auto cleanup =
            GoldFiles::readObject(m_config.unlockDirectory + "/gold/cleanup.json").value("paths");
        if (!cleanup.isArray() || cleanup.toArray().isEmpty()) {
            throw StorageFailure{AgentClient::tr("The unlock files have no cleanup inventory.")};
        }
        m_plan.manifest = m_config.manifest;
        m_plan.manifest["cleanup"] = cleanup;
        m_plan.manifest["unlockRoute"] = m_request.method;
        m_plan.payload.directories = m_directories.values();
        m_plan.payload.directories.sort();
        return m_plan;
    }

  private:
    void validateManifest()
    {
        if (m_config.platform !=
                AppCatalog::platformForDevice(m_request.model, m_request.firmware) ||
            m_config.manifest.value("schema").toDouble() != 1 ||
            m_config.manifest.contains("unlockRoute") ||
            m_config.manifest.value("platform").toString() != m_config.platform) {
            throw StorageFailure{AgentClient::tr(
                "The shared system manifest has the wrong device architecture or includes an "
                "unlock route.")};
        }
        const auto opkg = m_config.manifest.value("opkg").toObject();
        const auto packages = opkg.value("packages").toArray();
        if (opkg.value("bundle").toString() != "sdk") {
            throw StorageFailure{
                AgentClient::tr("The shared system does not contain an offline SDK.")};
        }
        for (const auto &package : packages) {
            if (!package.isString() || package.toString().isEmpty()) {
                throw StorageFailure{
                    AgentClient::tr("The shared system has an invalid package list.")};
            }
            m_plan.expectedPackages.append(package.toString());
        }
        const QStringList required{"opkg", "supernet", "usbnet-autoip", "udhcpd"};
        for (const auto &package : required) {
            if (!m_plan.expectedPackages.contains(package)) {
                throw StorageFailure{
                    AgentClient::tr("The shared system is missing a required setup package.")};
            }
        }
    }

    void validateRequiredFiles()
    {
        QStringList requiredFiles{"entry.sh", "sdk/install"};
        // Touch and the original Paperwhite share kindle5, but not K4's Java shell.
        const bool k4 = m_request.model == "K4" || m_request.model == "K4B";
        if (m_config.manifest.value("integration").toString() != (k4 ? "kindle4" : "oxide")) {
            throw StorageFailure{
                AgentClient::tr("The shared system has the wrong shell integration.")};
        }
        if (m_request.method == "spidercat") {
            requiredFiles.append("unlocks/jb.so");
        }
        validatePayloadFiles(requiredFiles);
        for (const auto &file : requiredFiles) {
            const QFileInfo info(m_config.sharedDirectory + '/' + file);
            if (!StoragePath::isRelative(file) || !info.isFile() || info.isSymLink() ||
                !info.isReadable() || info.size() <= 0 ||
                !info.canonicalFilePath().startsWith(m_config.sharedDirectory + '/')) {
                throw StorageFailure{
                    AgentClient::tr("The shared system is missing a required file: %1").arg(file)};
            }
        }
    }

    void validatePayloadFiles(QStringList &requiredFiles)
    {
        const auto payloadFiles = m_config.manifest.value("files").toArray();
        if (payloadFiles.isEmpty()) {
            throw StorageFailure{AgentClient::tr("The shared system has no native payload files.")};
        }
        QSet<QString> payloadDestinations;
        for (const auto &file : payloadFiles) {
            const auto destination = file.toObject().value("destination").toString();
            const auto mode = file.toObject().value("mode").toDouble();
            if (!StoragePath::isRelative(destination) ||
                (!destination.startsWith("bin/") && !destination.startsWith("lib/") &&
                 !destination.startsWith("share/")) ||
                (mode != 0644 && mode != 0755) || payloadDestinations.contains(destination)) {
                throw StorageFailure{
                    AgentClient::tr("The native payload has an invalid or duplicate destination.")};
            }
            payloadDestinations.insert(destination);
            requiredFiles.append(file.toObject().value("source").toString());
        }
    }

    void collectFiles(const QString &source, const QString &prefix, const QString &skip)
    {
        QDirIterator files(source,
                           QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                           QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString filename = files.next();
            const auto info = files.fileInfo();
            if (info.isSymLink() || (!info.isFile() && !info.isDir())) {
                throw StorageFailure{
                    AgentClient::tr("Offline inputs must contain regular files and directories.")};
            }
            const QString relative = QDir(source).relativeFilePath(filename);
            if (relative == skip) {
                continue;
            }
            const QString destination = prefix + relative;
            if (!StoragePath::isRelative(destination) || m_destinations.contains(destination) ||
                (!info.isDir() && m_directories.contains(destination))) {
                throw StorageFailure{
                    AgentClient::tr("The offline inputs have a conflicting destination: %1")
                        .arg(destination)};
            }
            if (info.isDir()) {
                m_directories.insert(destination);
                continue;
            }
            m_destinations.insert(destination);
            m_plan.payload.files.append({filename, source, destination, info.size() == 0});
        }
    }

    void collectSdk(const QString &sdkDirectory)
    {
        const QFileInfo root(sdkDirectory);
        if (!root.isDir() || root.isSymLink()) {
            throw StorageFailure{AgentClient::tr("The SDK downloads are missing.")};
        }
        const auto files = QDir(sdkDirectory).entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
        bool hasArchive = false;
        bool hasPackageList = false;
        for (const auto &info : files) {
            const auto name = info.fileName();
            if (info.isSymLink() || !info.isFile() || info.size() <= 0 ||
                (!name.endsWith(".ipk") && name != GoldFiles::SdkArchive &&
                 name != GoldFiles::SdkPackageList)) {
                throw StorageFailure{AgentClient::tr("The SDK downloads contain an invalid file.")};
            }
            hasArchive |= name == GoldFiles::SdkArchive;
            hasPackageList |= name == GoldFiles::SdkPackageList;
            const auto destination = "gold/sdk/" + name;
            if (m_destinations.contains(destination)) {
                throw StorageFailure{
                    AgentClient::tr("The SDK downloads conflict with the shared bundle.")};
            }
            m_destinations.insert(destination);
            m_plan.payload.files.append({info.filePath(), sdkDirectory, destination});
        }
        if (!hasArchive || !hasPackageList) {
            throw StorageFailure{AgentClient::tr("The SDK downloads are incomplete.")};
        }
    }

    const SetupRequest &m_request;
    const GoldConfiguration &m_config;
    OfflineBundle m_plan;
    QSet<QString> m_destinations{"gold/manifest.json", KindleStorageMetadata::pairingFile};
    QSet<QString> m_directories{"gold"};
};
} // namespace

OfflineBundle OfflineBundle::load(const SetupRequest &request,
                                  const GoldConfiguration &config,
                                  const QString &sdkDirectory)
{
    return BundleBuilder(request, config).build(sdkDirectory);
}
