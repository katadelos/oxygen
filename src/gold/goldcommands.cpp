#include "agentclient.h"
#include "appcatalog.h"
#include "goldfiles.h"
#include "storage/storageaccess.h"

#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>

QJsonObject AgentClient::command(const QString &operation, bool acknowledge)
{
    check();
    AgentTransport::Result process;
    try {
        process = m_transport->run(
            {"/var/local/gold/bin/gold", operation, m_status.session},
            {},
            {},
            45000,
            [this](const QJsonObject &event) { publish(event.value("message").toString()); },
            acknowledge);
    } catch (const StorageFailure &error) {
        fail(error.message);
    }
    const auto result = QJsonDocument::fromJson(process.output).object();
    if (result.isEmpty() || process.exitCode || !result.value("success").toBool()) {
        QString error = result.value("error").toObject().value("message").toString(
            tr("The Kindle could not complete the command."));
        const auto output = result.value("output").toString().trimmed();
        error +=
            "\n" +
            (output.isEmpty() ? QString::fromUtf8(process.error).trimmed() : output).right(1800);
        fail(error.trimmed());
    }
    if (result.value("session").toString() != m_status.session) {
        fail(tr("This Kindle belongs to a different Oxygen pairing."));
    }
    return result;
}

AgentTransport::Result
AgentClient::runSdk(const QStringList &arguments, const QByteArray &input, const QString &inputFile)
{
    check();
    return m_transport->run(
        QStringList{"/bin/sh", GoldCommand::SdkRunner} + arguments, input, inputFile, 1830000);
}

void AgentClient::readInstalledApps()
{
    const auto packages = runSdk({"/bin/sh", GoldCommand::SdkPackage, GoldCommand::ListInstalled});
    if (packages.exitCode) {
        fail(tr("Could not list installed packages: %1").arg(QString::fromUtf8(packages.error)));
    }
    auto installed = QString::fromUtf8(packages.output).split('\n', Qt::SkipEmptyParts);
    const auto reader = runReaderScript("status");
    if (reader.exitCode) {
        fail(tr("Could not inspect KOReader: %1").arg(QString::fromUtf8(reader.error)));
    }
    if (reader.output.trimmed() == "installed") {
        installed.append(AppCatalog::KOReaderId);
    }
    m_status.installedApps = std::move(installed);
}

void AgentClient::readStatus()
{
    readInstalledSystem();
    if (m_status.reconnecting && !m_trusted) {
        QFile pending(path(GoldFiles::PendingHosts));
        if (!pending.open(QIODevice::ReadOnly) || pending.size() > GoldFiles::MaxHostFileBytes) {
            fail(tr("The new pairing’s host key is unavailable."));
        }
        write(GoldFiles::KnownHosts, pending.readAll());
        pending.close();
        QFile::remove(path(GoldFiles::PendingHosts));
        m_trusted = true;
    }
    m_status.reconnecting = false;
    savePairing();
    publish();
}

void AgentClient::readInstalledSystem()
{
    const auto result = command(GoldCommand::SetupStatus);
    readInstalledApps();
    const auto device = result.value("device").toObject();
    if (!result.value("installed").toBool() ||
        device.value("platform").toString() != m_status.platform ||
        !device.value("opkgInstalled").toBool() || !device.value("scriptletsInstalled").toBool()) {
        fail(tr("The Kindle’s offline installation is incomplete."));
    }
    for (const auto &package : m_status.expectedPackages) {
        if (!AppCatalog::find(package) && !m_status.installedApps.contains(package)) {
            fail(tr("The offline installation is missing %1.").arg(package));
        }
    }

    m_status.verified = true;
    m_status.opkgInstalled = true;
    m_status.scriptletsInstalled = true;
    m_status.summary = tr("The offline system and bundled packages are installed.");
    m_status.goldVersion = device.value("version").toString();
    m_status.oxideVersion = device.value("oxideVersion").toString();
    const auto firmware = QRegularExpression(R"(\AKindle\s+([0-9]+(?:\.[0-9]+)+)(?:\s|$))")
                              .match(device.value("firmware").toString());
    if (firmware.hasMatch()) {
        m_status.firmware = firmware.captured(1);
    }
    m_status.setupComplete = result.value("finished").toBool();
}

void AgentClient::installApps(const QStringList &apps)
{
    check();
    m_status.error.clear();
    if (!m_status.verified || !m_transport->connected()) {
        fail(tr("Connect to the prepared Kindle before installing apps."));
    }
    const auto downloads = prepareDownloads(apps);
    m_status.requestedApps = apps;
    readStatus();
    const auto packages = AppCatalog::packages(apps);
    if (!packages.isEmpty()) {
        m_services.servePackages(m_status.session);
    }
    command(GoldCommand::BeginApps);
    if (!packages.isEmpty()) {
        installPackages(packages);
    }
    if (apps.contains(AppCatalog::KOReaderId)) {
        installReader(downloads);
    }
    command(GoldCommand::EndApps);
    savePairing();
    m_services.stopServing();
    publish(tr("Your selected apps are installed."));
}

void AgentClient::installPackages(const QStringList &packages)
{
    const auto mirror =
        QStringLiteral("http://127.0.0.1:%1/%2/").arg(m_httpPort).arg(m_status.session);
    const auto result = runSdk(
        QStringList{
            "/bin/sh", GoldCommand::SdkPackage, GoldCommand::InstallFeed, m_upstream, mirror} +
        packages);
    if (result.exitCode) {
        fail(tr("Package installation failed: %1")
                 .arg(QString::fromUtf8(result.error + result.output).trimmed()));
    }
    readStatus();
    for (const auto &package : packages) {
        if (!m_status.installedApps.contains(package)) {
            fail(tr("The package installation is missing %1.").arg(package));
        }
    }
}

void AgentClient::removeApp(const QString &app)
{
    check();
    m_status.error.clear();
    if (!m_status.setupComplete || !m_status.verified || !m_transport->connected() ||
        !m_status.installedApps.contains(app)) {
        fail(tr("Reconnect your paired Kindle before removing apps."));
    }
    if (!AppCatalog::find(app)) {
        fail(tr("This app is not in the Oxygen catalogue."));
    }
    command(GoldCommand::BeginApps);
    if (app == AppCatalog::KOReaderId) {
        const auto result = runReaderScript("remove");
        if (result.exitCode) {
            fail(tr("Could not uninstall KOReader: %1").arg(QString::fromUtf8(result.error)));
        }
    } else {
        const auto result =
            runSdk({"opkg", "-f", "/mnt/us/.eink-sdk/opkg/opkg.conf", "remove", app});
        if (result.exitCode) {
            fail(tr("Package removal failed: %1")
                     .arg(QString::fromUtf8(result.error + result.output).trimmed()));
        }
    }
    readStatus();
    if (m_status.installedApps.contains(app)) {
        fail(tr("The app is still installed. Try again."));
    }
    command(GoldCommand::EndApps);
    publish(tr("App uninstalled."));
}

void AgentClient::finishSetup()
{
    check();
    m_status.error.clear();
    if (m_status.setupComplete || m_status.restoringStorage) {
        publish();
        return;
    }
    if (!requestedAppsInstalled()) {
        fail(tr("Install the selected apps before finishing setup."));
    }
    const auto result = command(GoldCommand::FinishSetup, true);
    if (!result.value("finished").toBool()) {
        fail(tr("The Kindle did not finish setup."));
    }
    m_status.restoringStorage = result.value("rebooting").toBool();
    m_status.setupComplete = true;
    savePairing();
    m_services.stopServing();
    m_transport->disconnect();
    publish(m_status.restoringStorage
                ? tr("Restarting your Kindle. Keep the USB cable connected…")
                : tr("Setup is complete. Your apps are in the Kindle library."));
}

void AgentClient::disconnect()
{
    check();
    m_status.error.clear();
    if (!m_status.setupComplete || !m_transport->connected()) {
        fail(tr("Reconnect your paired Kindle before disconnecting management."));
    }
    if (!command(GoldCommand::Disconnect, true).value("disconnected").toBool()) {
        fail(tr("The Kindle did not close device management."));
    }
    m_transport->disconnect();
    m_services.stopServing();
    m_status.verified = false;
    publish(tr("Disconnected. Open Oxygen on your Kindle to manage it again."));
}

void AgentClient::storageReturned()
{
    if (!m_status.restoringStorage) {
        return;
    }
    m_status.restoringStorage = false;
    m_status.error.clear();
    m_status.setupComplete = true;
    savePairing();
    publish(tr("Setup is complete. Your apps are in the Kindle library."));
}
