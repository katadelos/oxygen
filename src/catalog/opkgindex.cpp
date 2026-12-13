#include "opkgindex.h"

#include "gold/downloadreply.h"

#include <QCoreApplication>
#include <QHash>
#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QSet>

#include <utility>

namespace
{
using Fields = QHash<QByteArray, QString>;

bool readField(QByteArrayView line, Fields &fields, QByteArray &key)
{
    if (line.startsWith(' ') || line.startsWith('\t')) {
        if (key.isEmpty()) {
            return false;
        }
        auto &value = fields[key];
        const auto continuation = QString::fromUtf8(line.trimmed());
        if (key == "description" && continuation == ".") {
            value += '\n';
        } else {
            if (!value.isEmpty() && !value.endsWith('\n')) {
                value += ' ';
            }
            value += continuation;
        }
        return true;
    }
    const auto colon = line.indexOf(':');
    if (colon <= 0) {
        return false;
    }
    key = line.first(colon).toByteArray().toLower();
    for (const char c : key) {
        if (c < '!' || c > '~') {
            return false;
        }
    }
    if (fields.contains(key)) {
        return false;
    }
    fields.insert(key, QString::fromUtf8(line.sliced(colon + 1).trimmed()));
    return true;
}

// Packages indexes and the device's status file use the same control paragraphs.
template <typename Visit>
bool readParagraphs(QByteArrayView data, Visit visit, QByteArray *stanza = nullptr)
{
    if (data.contains('\0')) {
        return false;
    }
    Fields fields;
    QByteArray key;
    while (!data.isEmpty()) {
        const auto newline = data.indexOf('\n');
        auto line = newline < 0 ? data : data.first(newline);
        data = newline < 0 ? QByteArrayView{} : data.sliced(newline + 1);
        if (line.endsWith('\r')) {
            line.chop(1);
        }
        if (line.trimmed().isEmpty()) {
            if (!fields.isEmpty() && !visit(fields)) {
                return false;
            }
            fields.clear();
            key.clear();
            if (stanza) {
                stanza->clear();
            }
        } else if (!line.startsWith('#')) {
            if (!readField(line, fields, key)) {
                return false;
            }
            if (stanza) {
                stanza->append(line);
                stanza->append('\n');
            }
        }
    }
    return fields.isEmpty() || visit(fields);
}

bool validVersion(const QString &version)
{
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9][A-Za-z0-9+.:_~-]*\z)");
    return pattern.match(version).hasMatch();
}

struct Installed {
    QSet<QString> provides, dependencies;
    bool installed = false, essential = false;
};

bool readDependencies(const Fields &fields, QSet<QString> &dependencies)
{
    // The internal opkg remover records every named alternative, without comparing
    // versions or selecting providers. Only installation uses those constraints.
    static const QRegularExpression term(
        R"(\A([A-Za-z0-9][A-Za-z0-9+._:-]*)(?:\s*\(\s*(?:<<|<=|=|>=|>>|<|>)\s*[A-Za-z0-9][A-Za-z0-9+.:_~-]*\s*\))?\s*(\*)?\z)");
    for (const auto *key : {"depends", "pre-depends", "recommends"}) {
        const auto value = fields.value(key);
        if (value.isEmpty()) {
            continue;
        }
        for (const auto &group : value.split(',')) {
            QStringList names;
            bool greedy = false;
            for (const auto &alternative : group.split('|')) {
                const auto match = term.match(alternative.trimmed());
                if (!match.hasMatch()) {
                    return false;
                }
                names.append(match.captured(1));
                greedy |= match.hasCaptured(2);
            }
            // A starred Depends is a greedy installation suggestion. Pre-Depends
            // and Recommends retain their own types in opkg even with a star.
            if (!greedy || QLatin1StringView(key) != "depends") {
                dependencies.unite(QSet<QString>(names.cbegin(), names.cend()));
            }
        }
    }
    return true;
}

bool readInstalled(const Fields &fields, QMap<QString, Installed> &records)
{
    static const QStringList wants{"unknown", "install", "deinstall", "purge"};
    static const QStringList flags{
        "ok", "reinstreq", "hold", "replace", "noprune", "prefer", "obsolete", "user"};
    static const QStringList states{"installed",
                                    "not-installed",
                                    "unpacked",
                                    "half-configured",
                                    "half-installed",
                                    "config-files",
                                    "post-inst-failed",
                                    "removal-failed"};
    const auto name = fields.value("package");
    const auto status = fields.value("status").simplified().split(' ');
    if (!OpkgIndex::validPackageName(name) || status.size() != 3 || !wants.contains(status[0]) ||
        !states.contains(status[2])) {
        return false;
    }
    const auto stateFlags = status[1].split(',');
    for (const auto &flag : stateFlags) {
        if (!flags.contains(flag)) {
            return false;
        }
    }
    if (status[2] != "installed" && status[2] != "unpacked") {
        return true;
    }
    if (!validVersion(fields.value("version")) || fields.value("architecture").isEmpty()) {
        return false;
    }
    const auto essential = fields.value("essential").toLower();
    if (!essential.isEmpty() && essential != "yes" && essential != "no") {
        return false;
    }

    auto &record = records[name];
    // The SDK lists only fully installed, healthy packages. Unpacked packages
    // still count as parents in opkg's removal check.
    record.installed |= status[2] == "installed" && !stateFlags.contains("reinstreq") &&
                        !stateFlags.contains("obsolete");
    record.essential |= essential == "yes";
    record.provides.insert(name);
    if (!fields.value("provides").isEmpty()) {
        for (const auto &entry : fields.value("provides").split(',')) {
            const auto alias = entry.trimmed();
            if (alias.isEmpty()) {
                return false;
            }
            // opkg 0.7 registers the whole trimmed Provides item as an alias.
            record.provides.insert(alias);
        }
    }
    return readDependencies(fields, record.dependencies);
}
} // namespace

bool OpkgIndex::validPackageName(const QString &name)
{
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9][A-Za-z0-9+._-]*\z)");
    return pattern.match(name).hasMatch();
}

bool OpkgIndex::Package::validDownload() const
{
    static const QRegularExpression filenamePattern(R"(\A[A-Za-z0-9][A-Za-z0-9+_.~:-]*\.ipk\z)");
    static const QRegularExpression digestPattern(R"(\A[a-f0-9]{64}\z)");
    constexpr qint64 packageLimit = 512LL * 1024 * 1024;
    return size > 0 && size <= packageLimit && filenamePattern.match(filename).hasMatch() &&
           digestPattern.match(digest).hasMatch();
}

QUrl OpkgIndex::feedRoot(const QString &address)
{
    const QUrl source(address, QUrl::StrictMode);
    if (!source.isValid() || (source.scheme() != "https" && source.scheme() != "http") ||
        source.host().isEmpty() || !source.userInfo().isEmpty() || source.hasQuery() ||
        source.hasFragment()) {
        return {};
    }
    const auto encoded = source.toEncoded();
    return encoded.endsWith('/') ? source : QUrl::fromEncoded(encoded + '/', QUrl::StrictMode);
}

QList<OpkgIndex::Package> OpkgIndex::parse(const QByteArray &data,
                                           const QString &platform,
                                           QString &error,
                                           QByteArray *filteredIndex)
{
    QList<Package> packages;
    QByteArray stanza;
    if (filteredIndex) {
        filteredIndex->clear();
    }
    const auto record = [&](const Fields &fields) {
        const auto architecture = fields.value("architecture");
        if (architecture.isEmpty()) {
            return false;
        }
        if (architecture != platform && architecture != "all") {
            return true;
        }
        Package package;
        package.name = fields.value("package");
        package.version = fields.value("version");
        if (!validPackageName(package.name) || !validVersion(package.version)) {
            return false;
        }
        package.architecture = architecture;
        package.section = fields.value("section");
        package.description = fields.value("description").trimmed();
        package.filename = fields.value("filename");
        package.size = fields.value("size").toLongLong();
        package.digest = fields.value("sha256sum").toLower();
        packages.append(std::move(package));
        if (filteredIndex) {
            filteredIndex->append(stanza);
            filteredIndex->append('\n');
        }
        return true;
    };
    if (!readParagraphs(data, record, filteredIndex ? &stanza : nullptr)) {
        if (filteredIndex) {
            filteredIndex->clear();
        }
        error = QCoreApplication::translate("OpkgIndex",
                                            "The package index contains an invalid record.");
        return {};
    }
    error.clear();
    return packages;
}

std::optional<OpkgIndex::Inventory> OpkgIndex::installedInventory(const QByteArray &status)
{
    QMap<QString, Installed> records;
    if (!readParagraphs(status,
                        [&](const Fields &fields) { return readInstalled(fields, records); }) ||
        records.isEmpty()) {
        return std::nullopt;
    }

    QHash<QString, QSet<QString>> parents;
    for (auto it = records.cbegin(); it != records.cend(); ++it) {
        for (const auto &name : it->dependencies) {
            parents[name].insert(it.key());
        }
    }
    Inventory result;
    for (auto it = records.cbegin(); it != records.cend(); ++it) {
        if (!it->installed) {
            continue;
        }
        result.installed.append(it.key());
        if (it->essential) {
            result.essential.append(it.key());
        }
        QSet<QString> requiredBy;
        for (const auto &alias : it->provides) {
            requiredBy.unite(parents.value(alias));
        }
        if (!requiredBy.isEmpty()) {
            auto names = requiredBy.values();
            names.sort();
            result.requiredBy.insert(it.key(), names);
        }
    }
    if (result.installed.isEmpty()) {
        return std::nullopt;
    }
    return result;
}

void OpkgIndex::fetch(QNetworkAccessManager &network,
                      QObject *receiver,
                      QPointer<QNetworkReply> &active,
                      const QUrl &root,
                      const QString &platform,
                      Fetched done,
                      const QByteArray &etag)
{
    QNetworkRequest request(root.resolved(QUrl(platform + "/Packages")));
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                         QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setTransferTimeout(DownloadTransferTimeoutMs);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Oxygen");
    if (!etag.isEmpty()) {
        request.setRawHeader("If-None-Match", etag);
    }
    active = network.get(request);
    readDownload(active,
                 receiver,
                 sizeLimit,
                 [conditional = !etag.isEmpty(), done = std::move(done)](QNetworkReply *reply,
                                                                         QByteArray bytes) {
                     QString error;
                     const auto status =
                         reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                     const bool success = status == 200 || (conditional && status == 304);
                     if (bytes.size() > sizeLimit) {
                         error = QCoreApplication::translate(
                             "OpkgIndex", "The package index exceeded its size limit.");
                     } else if (reply->error() != QNetworkReply::NoError || !success) {
                         error = QCoreApplication::translate(
                                     "OpkgIndex", "Could not download the package index: %1")
                                     .arg(reply->errorString());
                     }
                     done(reply, std::move(bytes), std::move(error));
                 });
}
