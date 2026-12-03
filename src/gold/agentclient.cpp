#include "agentclient.h"

#include "appcatalog.h"
#include "bundledownload.h"
#include "goldconfiguration.h"
#include "goldfiles.h"
#include "offlinebundle.h"
#include "storage/storageaccess.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace
{
QStringList stringList(const QJsonArray &values)
{
    QStringList result;
    for (const auto &value : values) {
        if (value.isString()) {
            result.append(value.toString());
        }
    }
    return result;
}
} // namespace

AgentClient::AgentClient(std::unique_ptr<AgentTransport> transport,
                         AgentServices services,
                         Changed changed)
    : m_transport(std::move(transport)), m_services(std::move(services)),
      m_changed(std::move(changed))
{
}

AgentClient::~AgentClient() = default;

QString AgentClient::tr(const char *text)
{
    return QCoreApplication::translate("AgentClient", text);
}

void AgentClient::setCancellation(std::shared_ptr<std::atomic_bool> cancelled)
{
    m_cancelled = std::move(cancelled);
    m_transport->setCancellation(m_cancelled);
}

void AgentClient::check() const
{
    if (m_cancelled && m_cancelled->load()) {
        throw StorageCancelled{};
    }
}

void AgentClient::publish(const QString &summary)
{
    if (!summary.isEmpty()) {
        m_status.summary = summary;
    }
    if (m_changed) {
        m_changed(state(), downloads());
    }
}

void AgentClient::fail(const QString &message)
{
    m_status.reconnecting = false;
    closeTransport();
    reportError(message);
}

void AgentClient::closeTransport()
{
    m_transport->disconnect();
    m_status.clearConnection();
}

void AgentClient::reportError(const QString &message)
{
    m_status.error = message;
    publish();
    throw StorageFailure{message};
}

DownloadStatus AgentClient::downloads() const
{
    return m_downloadStatus;
}

bool PreparedApps::readerOnly(const QStringList &apps, const QStringList &sdkPackages)
{
    return sdkPackages.isEmpty() && !apps.isEmpty() &&
           apps.count(AppCatalog::KOReaderId) == apps.size();
}

PreparedApps AgentClient::prepareDownloads(const QStringList &apps, const QStringList &sdkPackages)
{
    check();
    m_status.error.clear();
    const auto directory = QDir(m_services.dataRoot).filePath("apps/" + m_status.platform);
    m_downloadStatus = {true, false, {}, tr("Preparing app downloads…")};
    publish();
    try {
        auto prepared =
            m_services.prepareApps(apps, m_status.platform, m_upstream, directory, sdkPackages);
        check();
        if (!PreparedApps::readerOnly(apps, sdkPackages)) {
            m_status.availablePackages = prepared.availablePackages;
            m_status.catalogueKnown = true;
        }
        for (const auto &app : apps) {
            if (app != AppCatalog::KOReaderId && !m_status.availablePackages.contains(app)) {
                throw StorageFailure{
                    tr("%1 is not available in this Kindle’s package feed.").arg(app)};
            }
        }
        m_downloadStatus = {false, true, {}, {}};
        publish();
        return prepared;
    } catch (const StorageFailure &failure) {
        m_downloadStatus = {false, false, failure.message, failure.message};
        publish();
        throw;
    } catch (const StorageCancelled &) {
        m_downloadStatus.busy = false;
        publish();
        throw;
    }
}

void AgentClient::cancel()
{
    closeTransport();
    m_services.stopServing();
    m_downloadStatus.busy = false;
    m_status.reconnecting = false;
    m_status.error.clear();
    publish();
}

void AgentClient::reset()
{
    cancel();
    const auto identity = m_status.deviceIdentity;
    m_status = {};
    m_status.deviceIdentity = identity;
    m_trusted = false;
    m_downloadStatus = {};
    m_directory.clear();
    m_upstream.clear();
    m_files.clear();
    m_bundleDirectory.reset();
    publish();
}

AgentTransport &AgentClient::pairedTransport(const QString &peer)
{
    if (peer.isEmpty() || peer != m_status.session || !m_trusted || !m_status.verified ||
        !m_transport->connected())
        throw StorageFailure{tr("Reconnect the paired Kindle and try again.")};
    return *m_transport;
}

void AgentClient::poll()
{
    if (!m_transport->poll() && m_status.verified) {
        m_status.clearConnection();
        publish();
    }
}

QString AgentClient::path(const QString &name) const
{
    return m_directory.isEmpty() ? QString() : QDir(m_directory).filePath(name);
}

bool AgentClient::write(const QString &name, const QByteArray &data)
{
    QSaveFile file(path(name));
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
        file.write(data) != data.size() || !file.commit()) {
        fail(tr("Oxygen could not save its pairing files."));
        return false;
    }
    return true;
}

QStringList AgentClient::pairingDirectories() const
{
    const QDir root(QDir(m_services.dataRoot).filePath("setup"));
    QStringList result;
    for (const auto &directory :
         root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Time)) {
        if (QFileInfo::exists(directory.filePath() + '/' + GoldFiles::DesktopRecord)) {
            result.append(directory.filePath());
        }
    }
    return result;
}

void AgentClient::savePairing()
{
    const QJsonObject pairing{
        {"schema", 1},
        {"session", m_status.session},
        {"deviceIdentity", m_status.deviceIdentity},
        {"method", m_status.method},
        {"model", m_status.model},
        {"firmware", m_status.firmware},
        {"platform", m_status.platform},
        {"upstreamUrl", m_upstream},
        {"setupComplete", m_status.setupComplete},
        {"requestedApps", QJsonArray::fromStringList(m_status.requestedApps)}};
    write(GoldFiles::DesktopRecord, QJsonDocument(pairing).toJson());
    m_services.pairingsChanged();
}

bool AgentClient::loadPairing(const QString &directory, bool allowUntrusted)
{
    if (QFileInfo(directory).isSymLink()) {
        return false;
    }
    const QDir dir(directory);
    const auto saved = GoldFiles::readObject(dir.filePath(GoldFiles::DesktopRecord));
    const auto pairing = GoldFiles::readObject(dir.filePath(GoldFiles::PairingRecord));
    const auto session = saved.value("session").toString();
    const auto platform = saved.value("platform").toString();
    const QUrl upstream(saved.value("upstreamUrl").toString());
    if (saved.value("schema").toInt() != 1 || pairing.value("schema").toInt() != 1 ||
        !GoldFiles::validSession(session) ||
        pairing.value("session").toString() != session ||
        !AppCatalog::isSupportedPlatform(platform) || !upstream.isValid() ||
        (upstream.scheme() != "https" && upstream.scheme() != "http") ||
        upstream.host().isEmpty() || !upstream.userInfo().isEmpty() || upstream.hasQuery() ||
        upstream.hasFragment()) {
        return false;
    }
    for (const auto &name : {GoldFiles::DesktopRecord,
                             GoldFiles::PairingRecord,
                             GoldFiles::PrivateKey,
                             GoldFiles::PublicKey}) {
        const QFileInfo file(dir.filePath(name));
        if (!file.isFile() || file.isSymLink() || !file.isReadable() || !file.size()) {
            return false;
        }
    }
    QFile publicKey(dir.filePath(GoldFiles::PublicKey));
    if (!publicKey.open(QIODevice::ReadOnly) || publicKey.size() > 1024 ||
        QString::fromUtf8(publicKey.readAll()).trimmed() != pairing.value("publicKey").toString()) {
        return false;
    }
    const QFileInfo known(dir.filePath(GoldFiles::KnownHosts));
    const bool trusted = known.isFile() && !known.isSymLink() && known.isReadable() && known.size();
    if (!trusted && (!allowUntrusted || saved.value("setupComplete").toBool() || known.exists())) {
        return false;
    }
    if (m_status.session != session) {
        m_downloadStatus = {};
        m_status.catalogueKnown = false;
        m_status.availablePackages.clear();
    }
    m_directory = directory;
    m_status.session = session;
    m_status.deviceIdentity = saved.value("deviceIdentity").toString();
    m_status.method = saved.value("method").toString();
    m_status.model = saved.value("model").toString();
    m_status.firmware = saved.value("firmware").toString();
    m_status.platform = platform;
    m_upstream = upstream.toString();
    m_status.setupComplete = saved.value("setupComplete").toBool();
    m_status.prepared = true;
    m_trusted = trusted;
    m_status.verified = false;
    m_status.error.clear();
    m_status.expectedPackages = stringList(GoldFiles::readObject(dir.filePath(GoldFiles::Manifest))
                                               .value("opkg")
                                               .toObject()
                                               .value("packages")
                                               .toArray());
    m_status.clearInventory();
    m_status.requestedApps = stringList(saved.value("requestedApps").toArray());
    m_status.summary = tr("Open Oxygen in your Kindle library to connect for device management.");
    return true;
}

void AgentClient::identify(const QString &identity, const QString &session)
{
    if (m_transport->connected()) {
        return;
    }
    const bool newIdentity =
        !identity.isEmpty() && (identity != m_status.deviceIdentity || m_directory.isEmpty());
    if (newIdentity) {
        if (m_status.setupComplete) {
            reset();
        }
        m_status.deviceIdentity = identity;
    }
    static const QRegularExpression usb(R"(\Ausb:[0-9a-f]{32}\z)");
    bool findIdentity = newIdentity && usb.match(identity).hasMatch();
    const bool hasMarker = GoldFiles::validSession(session);
    if (!findIdentity && (!hasMarker || session == m_status.session)) {
        return;
    }

    QString markerDirectory;
    for (const auto &directory : pairingDirectories()) {
        const auto saved = GoldFiles::readObject(directory + '/' + GoldFiles::DesktopRecord);
        if (!saved.value("setupComplete").toBool()) {
            continue;
        }
        if (findIdentity && saved.value("deviceIdentity").toString() == identity &&
            loadPairing(directory)) {
            findIdentity = false;
            publish();
        }
        if (hasMarker && markerDirectory.isEmpty() &&
            saved.value("session").toString() == session) {
            markerDirectory = directory;
        }
    }
    // The public storage marker can select another saved record. SSH still verifies its pin.
    if (markerDirectory.isEmpty() || session == m_status.session) {
        return;
    }
    const auto deviceIdentity = m_status.deviceIdentity;
    if (!loadPairing(markerDirectory)) {
        return;
    }
    if (!deviceIdentity.isEmpty()) {
        m_status.deviceIdentity = deviceIdentity;
    }
    publish();
}

void AgentClient::preparePairingDirectory()
{
    // App choices can change after a failed attempt without abandoning the
    // unfinished device pairing and its existing authorized key.
    const QString pairingContext = m_status.deviceIdentity + ':' + m_status.method + ':' +
                                   m_status.model + ':' + m_status.firmware;
    const QString identifier = QString::fromLatin1(
        QCryptographicHash::hash(pairingContext.toUtf8(), QCryptographicHash::Sha256).toHex());
    m_directory = QDir(m_services.dataRoot).filePath("setup/" + identifier);
    if (!QDir().mkpath(m_directory) || QFileInfo(m_directory).isSymLink() ||
        !QFile::setPermissions(m_directory,
                               QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        fail(tr("Oxygen could not create its private pairing folder."));
    }
}

bool AgentClient::prepareBrowserDialog(const QString &unlock)
{
    QFile dialog(unlock + "/winterbreak2/dialoger.html");
    if (!dialog.open(QIODevice::ReadOnly) || dialog.size() > 65536) {
        fail(tr("The WinterBreak2 dialog could not be read."));
        return false;
    }
    auto html = dialog.readAll();
    const QByteArray marker = "unique_id: \"winterbreak2\"";
    if (html.count(marker) != 1) {
        fail(tr("The WinterBreak2 dialog has an unexpected request ID."));
        return false;
    }
    // A restaged attempt must not reuse a transfer still waiting to retry.
    html.replace(marker,
                 "unique_id: \"oxygen-" + QUuid::createUuid().toString(QUuid::Id128).toLatin1() +
                     '"');
    if (!write("dialoger.html", html)) {
        return false;
    }
    for (auto &file : m_files) {
        if (file.destination == "winterbreak2/dialoger.html") {
            file.source = path("dialoger.html");
            file.localRoot = m_directory;
            break;
        }
    }
    return true;
}

bool AgentClient::requestedAppsInstalled() const
{
    return m_status.verified && !m_status.requestedApps.isEmpty() &&
           std::all_of(m_status.requestedApps.cbegin(),
                       m_status.requestedApps.cend(),
                       [this](const QString &app) { return m_status.installedApps.contains(app); });
}

AgentStatus AgentClient::state() const
{
    auto result = m_status;
    result.connected = m_transport->connected();
    if (!result.connected) {
        result.clearConnection();
    }
    result.appsInstalled = result.connected && requestedAppsInstalled();
    result.finished = m_status.setupComplete && !m_status.restoringStorage;
    result.paired = !m_status.session.isEmpty();
    return result;
}

void AgentClient::prepareBundle(const SetupRequest &request)
{
    check();
    const auto &method = request.method;
    const auto &model = request.model;
    const auto &firmware = request.firmware;
    const auto &apps = request.apps;
    m_status.error.clear();
    if (m_status.setupComplete) {
        fail(tr("This Kindle is already paired. Install apps from device management."));
        return;
    }
    reset();
    m_downloadStatus = {true, false, {}, tr("Preparing unlock bundle…")};
    publish();
    try {
        m_bundleDirectory = BundleDownload::prepare(request,
                                                    m_services.dataRoot,
                                                    m_services.fetchBundleFile,
                                                    [this](const QString &message) {
                                                        m_downloadStatus.summary = message;
                                                        publish();
                                                    });
    } catch (const StorageFailure &failure) {
        m_downloadStatus = {false, false, failure.message, failure.message};
        fail(failure.message);
    }
    const auto root = m_bundleDirectory->path();
    GoldConfiguration::SetupFeed feed;
    try {
        feed = GoldConfiguration::setupFeed(request, root);
    } catch (const StorageFailure &failure) {
        m_downloadStatus = {false, false, failure.message, failure.message};
        fail(failure.message);
    }
    m_status.requestedApps = apps;
    m_status.method = method;
    m_status.model = model;
    m_status.firmware = firmware;
    m_status.platform = feed.platform;
    m_upstream = feed.upstream;
    const auto downloads = prepareDownloads(apps, feed.packages);
    const auto bundle = OfflineBundle::load(method, model, firmware, root, downloads.sdkDirectory);
    if (!bundle.error.isEmpty()) {
        fail(bundle.error);
        return;
    }
    m_status.platform = bundle.platform;
    m_status.expectedPackages = bundle.expectedPackages;
    m_files = bundle.files;
    const auto &unlock = bundle.unlockDirectory;
    const auto &manifest = bundle.manifest;
    preparePairingDirectory();
    if (GoldFiles::readObject(path(GoldFiles::DesktopRecord)).value("setupComplete").toBool()) {
        if (!loadPairing(m_directory)) {
            fail(tr("The saved pairing is incomplete. Restore Oxygen’s pairing files before "
                    "reconnecting."));
            return;
        }
        publish();
        return;
    }
    if (method == "winterbreak2" && !prepareBrowserDialog(unlock)) {
        return;
    }
    if (!write(GoldFiles::Manifest, QJsonDocument(manifest).toJson())) {
        return;
    }
    m_files.append({path(GoldFiles::Manifest), m_directory, "gold/manifest.json", false, true, {}});
    preparePairingKey();
}

AgentTransport::Endpoint AgentClient::sshEndpoint() const
{
    const auto &hosts =
        m_status.reconnecting && !m_trusted ? GoldFiles::PendingHosts : GoldFiles::KnownHosts;
    return {KindleSsh::Host,
            KindleSsh::Port,
            KindleSsh::User,
            path(GoldFiles::PrivateKey),
            path(hosts)};
}

void AgentClient::connectAgent()
{
    publish(tr("Connecting to your Kindle…"));
    try {
        m_httpPort = m_services.listen();
        m_transport->connect(sshEndpoint(), m_httpPort);
    } catch (const StorageFailure &error) {
        fail(error.message);
    }
    readStatus();
}

AgentTransport::Result AgentClient::runReaderScript(const QString &action,
                                                    const QStringList &arguments)
{
    QFile script(":/scripts/device/koreader.sh");
    if (!script.open(QIODevice::ReadOnly)) {
        fail(tr("The KOReader installation script is missing."));
    }
    if (action != "status") {
        publish(tr("Preparing KOReader on your Kindle…"));
    }
    return runSdk(QStringList{"/bin/sh", "-s", "--", action, m_status.platform} + arguments,
                  script.readAll());
}

void AgentClient::installReader(const PreparedApps &downloads)
{
    auto result = runReaderScript("prepare");
    if (result.exitCode == GoldCommand::ReaderNeedsArchive) {
        if (downloads.readerArchive.isEmpty() || !QFileInfo::exists(downloads.readerArchive)) {
            throw StorageFailure{
                tr("The downloaded KOReader archive is missing. Download the apps again before "
                   "setup.")};
        }
        publish(tr("Transferring KOReader to your Kindle…"));
        result = runSdk({"/bin/sh", "-c", "umask 077; cat > /mnt/us/gold/oxygen-koreader.zip"},
                        {},
                        downloads.readerArchive);
        if (!result.exitCode) {
            result = runReaderScript("install",
                                     {downloads.readerVersion,
                                      downloads.readerDigest,
                                      QString::number(downloads.readerUnpacked)});
        }
    }
    if (result.exitCode) {
        throw StorageFailure{
            tr("KOReader setup failed: %1").arg(QString::fromUtf8(result.error).trimmed())};
    }
}
