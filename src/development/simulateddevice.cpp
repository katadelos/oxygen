#include "simulateddevice.h"

#include "catalog/appcatalog.h"
#include "gold/agentclient.h"
#include "gold/goldfiles.h"
#include "operations/fillerstorage.h"
#include "storage/filesystemaccess.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>

#include <archive.h>
#include <archive_entry.h>

namespace
{
constexpr qint64 defaultFreeBytes = 512LL * 1024 * 1024;
constexpr auto privateKey = "simulated private key\n";
constexpr auto publicKey =
    "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIE9YWUdFTlNJTVVMQVRFRERFVklDRUtFWTAwMDAwMDAw";

void writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        throw StorageFailure{"Cannot write simulator fixture."};
    }
}

QByteArray simulatedBytes(const QString &destination)
{
    if (destination.endsWith(".azw3", Qt::CaseInsensitive)) {
        QByteArray bytes(68, '\0');
        bytes.replace(60, 8, "BOOKMOBI");
        return bytes;
    }
    if (destination.endsWith(".sh", Qt::CaseInsensitive)) {
        return "#!/bin/sh\n# Oxygen simulated artifact\nexit 0\n";
    }
    return "Oxygen simulated artifact\n";
}

void checkArchiveWrite(int result)
{
    if (result != ARCHIVE_OK) {
        throw StorageFailure{"The simulated release could not be prepared."};
    }
}

} // namespace

class SimulatedDevice::Storage final : public FilesystemAccess
{
  public:
    Storage(const QString &path, StorageJobContext &context)
        : FilesystemAccess({{}, {}, path, {}}, context), root(path)
    {
    }

    QString root;
    qint64 budget = defaultFreeBytes;

    qint64 used() const
    {
        qint64 bytes = 0;
        QDirIterator files(
            root, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            files.next();
            bytes += files.fileInfo().size();
        }
        return bytes;
    }

    StorageCapacity capacity() override
    {
        m_context.check();
        return {qMax(qint64(0), budget - used()), qMax(budget, 1024LL * 1024 * 1024), true};
    }

    void configure(const FillerStatus &fixture)
    {
        QDir(root).removeRecursively();
        QDir().mkpath(root);
        if (fixture.ownedBytes > 0) {
            writeFile(QDir(root).filePath(FillerStorage::manifestPath),
                      FillerStorage::manifestContents);
            QFile filler(QDir(root).filePath(FillerStorage::filePath(0)));
            if (!filler.open(QIODevice::WriteOnly) || !filler.resize(fixture.ownedBytes)) {
                throw StorageFailure{"Cannot prepare simulated filler."};
            }
        }
        budget = (fixture.freeBytes >= 0 ? fixture.freeBytes : defaultFreeBytes) + used();
    }

  protected:
    void copyContents(QIODevice &source,
                      QFileDevice &target,
                      qint64 size,
                      const TransferProgress &progress) override
    {
        if (!source.isSequential()) {
            FilesystemAccess::copyContents(source, target, size, progress);
            return;
        }
        m_context.check();
        if (!target.resize(size)) {
            throw StorageFailure{"Cannot allocate simulated filler."};
        }
        if (progress) {
            progress(size);
        }
    }
};

void SimulatedDevice::check() const
{
    m_context.check();
    if (!m_commandError.isEmpty()) {
        throw StorageFailure{m_commandError};
    }
}

QJsonObject SimulatedDevice::status() const
{
    return {{"success", true},
            {"session", m_agent.session},
            {"installed", true},
            {"finished", m_agent.setupComplete},
            {"device",
             QJsonObject{{"platform", m_agent.platform},
                         {"opkgInstalled", true},
                         {"scriptletsInstalled", true},
                         {"version", m_agent.goldVersion},
                         {"oxideVersion", m_agent.oxideVersion},
                         {"firmware", "Kindle " + m_agent.firmware}}}};
}

AgentTransport::Result SimulatedDevice::runReader(const QString &action)
{
    auto &installed = m_agent.installedApps;
    if (action == "status") {
        return {0,
                installed.contains(AppCatalog::KOReaderId) ? QByteArray("installed") : QByteArray(),
                {}};
    }
    if (action == "prepare") {
        return {installed.contains(AppCatalog::KOReaderId) ? 0 : GoldCommand::ReaderNeedsArchive,
                {},
                {}};
    }
    if (action == "remove") {
        installed.removeAll(AppCatalog::KOReaderId);
    } else if (action == "install") {
        installed.append(AppCatalog::KOReaderId);
    }
    return {};
}

AgentTransport::Result SimulatedDevice::runSdk(const QStringList &args,
                                               const AgentTransport::Event &event)
{
    auto &installed = m_agent.installedApps;
    if (args.value(1) == GoldCommand::SdkPackage) {
        if (args.value(2) == GoldCommand::ListInstalled) {
            auto packages = m_agent.expectedPackages + installed;
            packages.removeAll(AppCatalog::KOReaderId);
            packages.removeDuplicates();
            return {0, packages.join('\n').toUtf8(), {}};
        }
        if (args.value(2) == GoldCommand::InstallFeed) {
            installed += args.mid(5);
            installed.removeDuplicates();
            if (event) {
                event(QJsonObject{{"message", "Installing apps"}});
            }
            return {};
        }
    }
    if (args.value(0) == "opkg" && args.value(3) == "remove") {
        installed.removeAll(args.value(4));
        return {};
    }
    if (args.value(0) == "/bin/sh" && args.value(1) == "-s") {
        return runReader(args.value(3));
    }
    if (args.value(0) == "/bin/sh" && args.value(1) == "-c") {
        return {}; // Simulated archive upload.
    }
    throw StorageFailure{"Unknown simulated SDK command"};
}

void SimulatedDevice::savePairing()
{
    if (!GoldFiles::validSession(m_agent.session)) {
        m_agent.session = QUuid::createUuid().toString(QUuid::Id128);
    }
    if (m_agent.platform.isEmpty()) {
        m_agent.platform = AppCatalog::platformForDevice(m_agent.model, m_agent.firmware);
    }
    const QDir directory(QDir(m_dataRoot).filePath("setup/" + m_agent.session));
    const QJsonObject desktop{{"schema", 1},
                              {"session", m_agent.session},
                              {"deviceIdentity", m_agent.deviceIdentity},
                              {"method", m_agent.method},
                              {"model", m_agent.model},
                              {"firmware", m_agent.firmware},
                              {"platform", m_agent.platform},
                              {"upstreamUrl", "https://katadelos.github.io/eink-opkg-beta/"},
                              {"setupComplete", m_agent.setupComplete},
                              {"requestedApps", QJsonArray::fromStringList(m_agent.requestedApps)}};
    writeFile(directory.filePath(GoldFiles::DesktopRecord), QJsonDocument(desktop).toJson());
    writeFile(
        directory.filePath(GoldFiles::PairingRecord),
        QJsonDocument(
            QJsonObject{{"schema", 1}, {"session", m_agent.session}, {"publicKey", publicKey}})
            .toJson());
    writeFile(directory.filePath(GoldFiles::PrivateKey), privateKey);
    writeFile(directory.filePath(GoldFiles::PublicKey), QByteArray(publicKey) + '\n');
    writeFile(directory.filePath(GoldFiles::KnownHosts),
              QByteArray(KindleSsh::Host) + ' ' + m_hostKey + '\n');
    writeFile(
        directory.filePath(GoldFiles::Manifest),
        QJsonDocument(
            QJsonObject{
                {"opkg",
                 QJsonObject{{"packages", QJsonArray::fromStringList(m_agent.expectedPackages)}}}})
            .toJson());
}

SimulatedDevice::SimulatedDevice(const QString &dataRoot)
    : m_storage(
          std::make_unique<Storage>(QFileInfo(m_userstore.path()).canonicalFilePath(), m_context)),
      m_dataRoot(dataRoot), m_hostKey(publicKey)
{
    if (dataRoot.isEmpty()) {
        throw StorageFailure{"Cannot create the simulator workspace."};
    }
}

SimulatedDevice::~SimulatedDevice() = default;

QString SimulatedDevice::storageRoot() const
{
    return m_storage->root;
}

StorageAccess &SimulatedDevice::storage()
{
    return *m_storage;
}

QVariantMap SimulatedDevice::wifiNetworks(const QString &peer) const
{
    if (!m_available || peer.isEmpty() || m_agent.session != peer)
        throw StorageFailure{AgentClient::tr("Reconnect the paired Kindle and try again.")};
    const auto saved = m_wifiProfiles.value(peer);
    QVariantList nearby;
    for (const auto &name : {QStringLiteral("Library Wi-Fi"), QStringLiteral("Guest Wi-Fi")}) {
        const bool known = std::any_of(saved.begin(), saved.end(), [&name](const QVariant &entry) {
            return entry.toMap().value("ssid").toString() == name;
        });
        if (!known)
            nearby.append(QVariantMap{{"ssid", name},
                                      {"security", name == "Guest Wi-Fi" ? "open" : "wpa2"},
                                      {"supported", true},
                                      {"connected", false}});
    }
    return {{"saved", saved}, {"nearby", nearby}, {"scanState", "ready"}};
}

void SimulatedDevice::addWifiNetwork(const QString &peer,
                                     const QString &ssid,
                                     const QString &security)
{
    const auto saved = wifiNetworks(peer).value("saved").toList();
    for (const auto &entry : saved) {
        if (entry.toMap().value("ssid").toString() == ssid)
            throw StorageFailure{QCoreApplication::translate(
                "WifiNetworks", "This network is already saved on the Kindle.")};
    }
    m_wifiProfiles[peer].append(QVariantMap{
        {"ssid", ssid}, {"security", security}, {"supported", true}, {"connected", false}});
}

void SimulatedDevice::setFixture(const DeviceFixture &fixture)
{
    m_agent = fixture.agent;
    if (!m_agent.deviceIdentity.isEmpty()) {
        m_hostKey = QByteArray("ssh-ed25519 ") +
                    ("simulated host " + m_agent.deviceIdentity.toUtf8()).toBase64();
    }
    m_commandError = fixture.commandError;
    m_available = fixture.connected;
    m_connected = false;
    m_storage->configure(fixture.filler);
    if (m_agent.paired) {
        savePairing();
    }
}

PreparedApps SimulatedDevice::prepareApps(const QStringList &apps,
                                          const QString &platform,
                                          const QString &directory,
                                          const QStringList &sdkPackages) const
{
    check();
    PreparedApps prepared;
    for (const auto &app : AppCatalog::entries()) {
        if (app.id != AppCatalog::KOReaderId) {
            prepared.availablePackages.append(app.id);
        }
    }
    if (apps.contains(AppCatalog::KOReaderId)) {
        prepared.readerVersion = "simulated";
        prepared.readerArchive = QDir(directory).filePath("koreader-simulated.zip");
        writeFile(prepared.readerArchive, "simulated KOReader archive");
    }
    if (sdkPackages.isEmpty()) {
        return prepared;
    }
    prepared.sdkDirectory = QDir(directory).filePath("sdk");
    writeFile(QDir(prepared.sdkDirectory).filePath(GoldFiles::SdkArchive), "simulated");
    QByteArray list;
    for (const auto &name : sdkPackages) {
        const auto file = name + "_simulated_" + platform + ".ipk";
        writeFile(prepared.sdkDirectory + '/' + file, "simulated");
        list += (name + '\t' + file + "\t1\n").toUtf8();
    }
    writeFile(QDir(prepared.sdkDirectory).filePath(GoldFiles::SdkPackageList), list);
    return prepared;
}

void SimulatedDevice::setSetup(const SetupRequest &setup)
{
    if (!setup.model.isEmpty()) {
        m_agent.model = setup.model;
        m_agent.firmware = setup.firmware;
    }
    m_agent.requestedApps = setup.apps;
}

void SimulatedDevice::setConnected(bool connected)
{
    m_available = connected;
}

bool SimulatedDevice::available() const
{
    return m_available;
}

void SimulatedDevice::setCancellation(std::shared_ptr<std::atomic_bool> cancelled)
{
    m_context.cancelled = std::move(cancelled);
}

void SimulatedDevice::generateKey(const QString &path)
{
    m_context.check();
    writeFile(path, privateKey);
    writeFile(path + ".pub", QByteArray(publicKey) + '\n');
}

QByteArray SimulatedDevice::scanHost(const QString &host)
{
    check();
    return available() ? host.toUtf8() + ' ' + m_hostKey + '\n' : QByteArray();
}

void SimulatedDevice::connect(const Endpoint &endpoint, quint16)
{
    check();
    if (!available()) {
        throw StorageFailure{"The simulated Kindle is disconnected."};
    }
    const auto directory = QFileInfo(endpoint.identityFile).absoluteDir();
    const auto saved = GoldFiles::readObject(directory.filePath(GoldFiles::DesktopRecord));
    const auto manifest = GoldFiles::readObject(directory.filePath(GoldFiles::Manifest));
    m_agent.session = saved.value("session").toString();
    m_agent.model = saved.value("model").toString();
    m_agent.firmware = saved.value("firmware").toString();
    m_agent.platform = saved.value("platform").toString();
    m_agent.goldVersion = manifest.value("version").toString(m_agent.goldVersion);
    m_agent.oxideVersion = manifest.value("oxideVersion").toString(m_agent.oxideVersion);
    m_agent.requestedApps = saved.value("requestedApps").toVariant().toStringList();
    m_agent.deviceIdentity = saved.value("deviceIdentity").toString();
    m_agent.expectedPackages =
        manifest.value("opkg").toObject().value("packages").toVariant().toStringList();
    m_connected = true;
}

AgentTransport::Result SimulatedDevice::run(const QStringList &arguments,
                                            const QByteArray &,
                                            const QString &,
                                            int,
                                            const Event &event,
                                            bool)
{
    check();
    if (!connected() || !available()) {
        throw StorageFailure{"The simulated Kindle is not connected."};
    }
    if (arguments.value(1) == GoldCommand::SdkRunner) {
        return runSdk(arguments.mid(2), event);
    }
    const auto action = arguments.value(1);
    QJsonObject result{{"success", true}, {"session", m_agent.session}};
    if (action == GoldCommand::SetupStatus) {
        result = status();
    } else if (action == GoldCommand::FinishSetup) {
        m_agent.setupComplete = true;
        result["finished"] = true;
        result["rebooting"] = false;
    } else if (action == GoldCommand::Disconnect) {
        result["disconnected"] = true;
    } else if (action != GoldCommand::BeginApps && action != GoldCommand::EndApps) {
        throw StorageFailure{"Unknown simulated Gold command: " + action};
    }
    return {0, QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n', {}};
}

void SimulatedDevice::disconnect()
{
    m_connected = false;
}

bool SimulatedDevice::connected() const
{
    return m_connected;
}

bool SimulatedDevice::poll()
{
    if (!available()) {
        m_connected = false;
    }
    return connected();
}

void SimulatedDevice::acquirePayload(const Payload &payload,
                                     QFile &target,
                                     StorageJobContext &context)
{
    context.check();
    if (payload.entries.isEmpty()) {
        const auto bytes = simulatedBytes(payload.destination);
        if (target.write(bytes) != bytes.size()) {
            throw StorageFailure{"The simulated release could not be prepared."};
        }
        return;
    }
    const std::unique_ptr<archive, decltype(&archive_write_free)> writer(archive_write_new(),
                                                                         archive_write_free);
    if (!writer) {
        throw StorageFailure{"The simulated release could not be prepared."};
    }
    checkArchiveWrite(archive_write_set_format_zip(writer.get()));
    checkArchiveWrite(archive_write_open(
        writer.get(),
        &target,
        nullptr,
        [](archive *, void *data, const void *bytes, size_t length) -> la_ssize_t {
            return static_cast<QFile *>(data)->write(static_cast<const char *>(bytes),
                                                     qint64(length));
        },
        nullptr));
    for (const auto &member : payload.entries) {
        context.check();
        const std::unique_ptr<archive_entry, decltype(&archive_entry_free)> entry(
            archive_entry_new(), archive_entry_free);
        if (!entry) {
            throw StorageFailure{"The simulated release could not be prepared."};
        }
        const auto name = member.source.toUtf8();
        const auto bytes = simulatedBytes(member.destination);
        archive_entry_set_pathname(entry.get(), name.constData());
        archive_entry_set_filetype(entry.get(), AE_IFREG);
        archive_entry_set_perm(entry.get(), 0600);
        archive_entry_set_size(entry.get(), bytes.size());
        checkArchiveWrite(archive_write_header(writer.get(), entry.get()));
        if (archive_write_data(writer.get(), bytes.constData(), bytes.size()) != bytes.size()) {
            throw StorageFailure{"The simulated release could not be prepared."};
        }
    }
    checkArchiveWrite(archive_write_close(writer.get()));
    context.check();
}
