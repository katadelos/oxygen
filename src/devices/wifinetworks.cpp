#include "wifinetworks.h"

#include "sshconnection.h"
#include "storage/storageaccess.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QPasswordDigestor>
#include <QThread>

#include <algorithm>

namespace
{
// profileData can include saved PSKs. Only forward the fields the page displays.
// The end marker preserves the LIPC exit status across the BusyBox awk pipeline.
constexpr auto readNetworks = R"SH(
svc=com.lab126.wifid
hashes() {
    { lipc-hash-prop -n "$svc" "$1" 2>/dev/null && echo END; } |
        awk '/^Hash Index: [0-9]+$/ || /^\t(essid|secured|smethod|connected|supported) = "/ {print}
             /^END$/ {ok=1} END {exit !ok}'
}
echo saved
hashes profileData || exit 1
echo current
hashes currentEssid || :
enabled=$(lipc-get-prop "$svc" enable 2>/dev/null) || { echo unavailable; exit 0; }
[ "$enabled" = 1 ] || { echo off; exit 0; }
if [ "$1" = scan ]; then
    lipc-set-prop "$svc" scan "" >/dev/null 2>&1 || { echo unavailable; exit 0; }
    tries=0
    while [ "$(lipc-get-prop "$svc" scanState 2>/dev/null)" != idle ]; do
        [ "$tries" -lt 12 ] || { echo unavailable; exit 0; }
        tries=$((tries + 1))
        sleep 1
    done
fi
echo nearby
hashes scanList || echo unavailable
)SH";

QVariantMap snapshot(const QByteArray &data)
{
    QMap<QString, QVariantMap> saved, nearby;
    QString current, section, scanState = "ready";
    QVariantMap record;
    auto finish = [&] {
        const auto name = record.value("essid").toString();
        if (!name.isEmpty()) {
            if (section == "saved")
                saved.insert(name, record);
            else if (section == "nearby" && !saved.contains(name))
                nearby.insert(name, record);
            else if (section == "current" && record.value("connected") == "yes")
                current = name;
        }
        record.clear();
    };
    for (const auto &line : data.split('\n')) {
        if (line.startsWith("Hash Index:") || line == "saved" || line == "nearby" ||
            line == "current") {
            finish();
            if (!line.startsWith("Hash Index:"))
                section = QString::fromLatin1(line);
        } else if (line == "off" || line == "unavailable") {
            scanState = QString::fromLatin1(line);
        } else if (line.startsWith('\t') && line.endsWith('"')) {
            const auto sep = line.indexOf(" = \"");
            if (sep > 1)
                record.insert(QString::fromLatin1(line.mid(1, sep - 1)),
                              QString::fromUtf8(line.mid(sep + 4, line.size() - sep - 5)));
        }
    }
    finish();
    auto rows = [&current](const QMap<QString, QVariantMap> &networks) {
        QVariantList result;
        for (const auto &entry : networks) {
            const QString ssid = entry.value("essid").toString();
            QString method = entry.value("smethod").toString().toLower();
            if (entry.value("secured") == "no")
                method = "open";
            else if (method.isEmpty())
                method = "wpa2";
            const bool connected = current == ssid;
            const QVariantMap row{{"ssid", ssid},
                                  {"security", method},
                                  {"connected", connected},
                                  {"supported",
                                   entry.value("supported") != "no" &&
                                       (method == "open" || method == "wpa" || method == "wpa2")}};
            if (connected)
                result.prepend(row);
            else
                result.append(row);
        }
        return result;
    };
    return {{"saved", rows(saved)}, {"nearby", rows(nearby)}, {"scanState", scanState}};
}

} // namespace

QString
WifiNetworks::validationError(const QString &ssid, const QString &security, const QString &password)
{
    const auto control = [](QChar ch) {
        return ch.category() == QChar::Other_Control;
    };
    if (ssid.isEmpty() || ssid.toUtf8().size() > 32 ||
        std::any_of(ssid.begin(), ssid.end(), control))
        return tr("Enter a network name of 1 to 32 bytes without control characters.");
    if (security == "open")
        return {};
    if (security != "wpa" && security != "wpa2")
        return tr("Choose a supported security type.");
    const auto bytes = password.toUtf8();
    const bool key =
        bytes.size() == 64 && std::all_of(bytes.begin(), bytes.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        });
    if (!key && (bytes.size() < 8 || bytes.size() > 63 ||
                 std::any_of(password.begin(), password.end(), control)))
        return tr("Enter an 8–63 byte password or a 64-digit hexadecimal key.");
    return {};
}

QVariantMap WifiNetworks::read(AgentTransport &transport, bool scan)
{
    const auto response = transport.run(
        {"sh", "-c", QLatin1StringView(readNetworks), "oxygen-wifi", scan ? "scan" : "list"},
        {},
        {},
        25000);
    if (response.exitCode != 0)
        throw StorageFailure{tr("Could not read the Kindle’s Wi-Fi networks.")};
    return snapshot(response.output);
}

QVariantMap WifiNetworks::add(AgentTransport &transport,
                              const QString &ssid,
                              const QString &security,
                              const QString &password)
{
    const auto error = validationError(ssid, security, password);
    if (!error.isEmpty())
        throw StorageFailure{error};
    const auto contains = [&ssid](const QVariantMap &networks) {
        const auto saved = networks.value("saved").toList();
        return std::any_of(saved.begin(), saved.end(), [&ssid](const QVariant &row) {
            return row.toMap().value("ssid").toString() == ssid;
        });
    };
    if (contains(read(transport, false)))
        throw StorageFailure{tr("This network is already saved on the Kindle.")};
    const auto name = ssid.toUtf8();
    auto escaped = name;
    escaped.replace("\\", "\\\\").replace("\"", "\\\"");
    QByteArray profile = "{essid=\"" + escaped + "\"";
    if (security == "open") {
        profile += ",secured=\"no\"";
    } else {
        const auto pass = password.toUtf8();
        const auto key =
            pass.size() == 64
                ? pass.toLower()
                : QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha1, pass, name, 4096, 32)
                      .toHex();
        profile += ",secured=\"yes\",smethod=\"" + security.toLatin1() + "\",psk=\"" + key +
                   "\",store_nw_user_pref=(0)";
    }
    profile += "}\n";
    // The hasharray goes over stdin. Neither the passphrase nor PSK belongs in argv or diagnostics.
    const auto response = transport.run(
        {"sh", "-c", "exec lipc-hash-prop com.lab126.wifid createProfile >/dev/null 2>&1"},
        profile,
        {},
        10000);
    if (response.exitCode != 0)
        throw StorageFailure{tr("The Kindle could not save this network.")};
    // wifid can acknowledge createProfile before the new profile is visible.
    QVariantMap updated;
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (attempt)
            QThread::msleep(200);
        try {
            updated = read(transport, false);
        } catch (const StorageFailure &) {
            break;
        }
        if (contains(updated))
            break;
    }
    return updated;
}
