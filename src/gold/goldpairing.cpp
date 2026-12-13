#include "agentclient.h"
#include "devices/kindleusb.h"
#include "goldfiles.h"
#include "storage/storageaccess.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>

namespace
{
QString pairedDeviceId(const QJsonObject &record)
{
    const auto session = GoldFiles::recordSession(record);
    if (session.isEmpty()) {
        return {};
    }
    const auto identity = record.value("deviceIdentity").toString();
    return identity.isEmpty() ? session : identity;
}

QByteArray hostKeyLine(const QByteArray &key)
{
    return QByteArray(KindleSsh::Host) + ' ' + KindleSsh::HostKeyType + ' ' + key;
}

QByteArray hostKey(const QByteArray &scan)
{
    QByteArray key;
    for (const auto &line : scan.split('\n')) {
        const auto fields = line.simplified().split(' ');
        if (fields.size() == 3 && fields[0] == KindleSsh::Host &&
            fields[1] == KindleSsh::HostKeyType) {
            if (!key.isEmpty() && key != fields[2]) {
                throw StorageFailure{
                    AgentClient::tr("The USB endpoint returned conflicting SSH identities.")};
            }
            key = fields[2];
        }
    }
    const auto decoded =
        QByteArray::fromBase64Encoding(key, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.isEmpty()) {
        throw StorageFailure{AgentClient::tr("The Kindle did not provide a valid SSH identity.")};
    }
    return key;
}
} // namespace

QList<PairedDevice> AgentClient::pairedDevices() const
{
    QList<PairedDevice> devices;
    QSet<QString> seen;
    for (const auto &directory : pairingDirectories()) {
        const auto record = GoldFiles::readObject(directory + '/' + GoldFiles::DesktopRecord);
        const auto id = pairedDeviceId(record);
        if (id.isEmpty() || seen.contains(id)) {
            continue;
        }
        seen.insert(id);
        const auto model = record.value("model").toString();
        const auto label = kindleModelLabel(model);
        devices.append({id,
                        model,
                        record.value("session").toString(),
                        label.isEmpty() ? model : label,
                        record.value("firmware").toString(),
                        record.value("setupComplete").toBool()});
    }
    return devices;
}

void AgentClient::forgetDevice(const QString &id)
{
    check();
    if (id.isEmpty()) {
        return;
    }
    // Retire whole records on the same volume before removing their keys. A reset
    // Kindle can then reuse its normal setup directory, even after an interruption.
    const QDir root(m_services.dataRoot);
    QTemporaryDir removed(root.filePath(".forget-XXXXXX"));
    bool success = removed.isValid() && !QFileInfo(root.filePath("setup")).isSymLink();
    bool forgotCurrent = false;
    for (const auto &directory : pairingDirectories()) {
        const auto record = GoldFiles::readObject(directory + '/' + GoldFiles::DesktopRecord);
        if (pairedDeviceId(record) != id) {
            continue;
        }
        const auto destination = removed.filePath(QFileInfo(directory).fileName());
        if (!success || !QDir().rename(directory, destination)) {
            success = false;
            break;
        }
        if (directory == m_directory) {
            forgotCurrent = true;
        }
    }
    if (removed.isValid() && !removed.remove()) {
        success = false;
    }
    if (forgotCurrent) {
        reset();
    } else {
        publish();
    }
    m_services.pairingsChanged();
    if (!success) {
        throw StorageFailure{tr("Oxygen could not remove the saved pairing from this computer.")};
    }
}

void AgentClient::preparePairingKey()
{
    const auto saved = GoldFiles::readObject(path(GoldFiles::PairingRecord));
    const bool existing = QFileInfo::exists(path(GoldFiles::PairingRecord));
    if (existing) {
        m_status.session = GoldFiles::recordSession(saved);
        if (m_status.session.isEmpty() || !QFileInfo::exists(path(GoldFiles::PrivateKey))) {
            fail(tr("The saved setup key is incomplete. Restore Oxygen’s setup files before "
                    "reconnecting."));
        }
        QFile known(path(GoldFiles::KnownHosts));
        m_trusted = known.open(QIODevice::ReadOnly) && !known.readAll().isEmpty();
    } else {
        QFile::remove(path(GoldFiles::PrivateKey));
        QFile::remove(path(GoldFiles::PublicKey));
        m_status.session = QUuid::createUuid().toString(QUuid::Id128);
        publish(tr("Preparing the offline bundle and pairing key…"));
        m_transport->generateKey(path(GoldFiles::PrivateKey));
    }
    QFile publicKey(path(GoldFiles::PublicKey));
    if (!publicKey.open(QIODevice::ReadOnly)) {
        fail(tr("The pairing public key is unavailable."));
    }
    const auto key = publicKey.readAll().trimmed();
    if (existing && QString::fromUtf8(key) != saved.value("publicKey").toString()) {
        fail(tr("The saved public key does not match Oxygen’s setup record."));
    }
    write(GoldFiles::PairingRecord, GoldFiles::pairingRecord(m_status.session, key));
    savePairing();
    m_payload.files.append(
        {path(GoldFiles::PairingRecord), m_directory, KindleStorageMetadata::pairingFile});
    write("authorized_keys", key + " oxygen-" + m_status.session.toUtf8() + '\n');
    m_payload.files.append(
        {path("authorized_keys"), m_directory, "supernet/authorized_keys", false, true});
    m_status.prepared = true;
    publish(tr("The offline bundle is ready to transfer."));
}

void AgentClient::connectPrepared()
{
    check();
    m_status.error.clear();
    if (!m_status.prepared) {
        fail(tr("Stage the offline bundle before connecting to the Kindle."));
    }
    if (m_transport->connected()) {
        readStatus();
        return;
    }
    if (!m_trusted) {
        const auto key = hostKey(m_transport->scanHost(KindleSsh::Host));
        write(GoldFiles::KnownHosts, hostKeyLine(key) + '\n');
        m_trusted = true;
    }
    connectAgent();
}

bool AgentClient::checkAvailability()
{
    const bool available = m_transport->available();
    if (!available && !m_status.connectionError.isEmpty()) {
        m_status.connectionError.clear();
        publish();
    }
    return available;
}

void AgentClient::connectPaired()
{
    check();
    m_status.error.clear();
    if (m_transport->connected() || m_status.restoringStorage || !checkAvailability()) {
        publish();
        return;
    }
    auto directories = pairingDirectories();
    if (directories.isEmpty()) {
        publish();
        return;
    }
    if (directories.removeAll(m_directory)) {
        directories.prepend(m_directory);
    }
    QByteArray scan;
    try {
        scan = m_transport->scanHost(KindleSsh::Host);
    } catch (const StorageFailure &) {
        m_status.connectionError.clear();
        publish();
        return;
    }
    if (!reconnectToHostKey(directories, hostKey(scan))) {
        m_status.connectionError.clear();
        publish(tr("The connected Kindle is not paired with this computer."));
        return;
    }
    m_status.reconnecting = true;
    try {
        connectAgent();
    } catch (const StorageFailure &failure) {
        if (m_trusted) {
            m_status.connectionError = failure.message;
            publish();
        }
        throw;
    }
}

void AgentClient::requireManagement(const QString &session)
{
    if (!m_transport->connected() || !m_status.verified) {
        connectPaired();
    }
    if (!m_transport->connected() || !m_status.verified || !m_status.setupComplete) {
        throw StorageFailure{QCoreApplication::translate(
            "DeviceJobs", "Reconnect the paired Kindle and try again.")};
    }
    if (session.isEmpty() || session != m_status.session) {
        throw StorageFailure{tr("This Kindle belongs to a different Oxygen pairing.")};
    }
}

bool AgentClient::reconnectToHostKey(const QStringList &directories, const QByteArray &key)
{
    const auto expected = hostKeyLine(key);
    QStringList pending;
    QString identified;
    for (const auto &directory : directories) {
        QFile known(directory + '/' + GoldFiles::KnownHosts);
        if (known.exists()) {
            if (!known.open(QIODevice::ReadOnly) || known.size() > GoldFiles::MaxHostFileBytes) {
                continue;
            }
            const auto lines = known.readAll().split('\n');
            const bool matches = std::any_of(lines.cbegin(), lines.cend(), [&](const auto &line) {
                return line.simplified() == expected;
            });
            if (matches && loadPairing(directory)) {
                return true;
            }
            continue;
        }
        const auto saved = GoldFiles::readObject(directory + '/' + GoldFiles::DesktopRecord);
        if (!saved.value("setupComplete").toBool()) {
            pending.append(directory);
            if (identified.isEmpty() && !m_status.deviceIdentity.isEmpty() &&
                saved.value("deviceIdentity").toString() == m_status.deviceIdentity) {
                identified = directory;
            }
        }
    }

    // On the first connection, prefer the unfinished record for this USB identity.
    // Without one, a single unfinished pairing is the only unambiguous candidate.
    if (identified.isEmpty() && pending.size() == 1) {
        identified = pending.first();
    }
    if (identified.isEmpty() || !loadPairing(identified, true)) {
        return false;
    }
    write(GoldFiles::PendingHosts, expected + '\n');
    return true;
}
