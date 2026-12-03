#include "appcatalog.h"

#include "gold/downloadreply.h"
#include "unlockcatalog.h"

#include <QColor>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSet>
#include <QTimer>
#include <QVersionNumber>

namespace
{
const QUrl bundledCatalog(QStringLiteral("qrc:/store/app-catalog.json"));
constexpr qsizetype metadataLimit = 1024 * 1024;

QStringList strings(const QJsonValue &value)
{
    QStringList result;
    const auto values = value.toArray();
    result.reserve(values.size());
    for (const auto &item : values) {
        result.append(item.toString());
    }
    return result;
}

bool validMetadata(const QJsonObject &document)
{
    if (!document.value("apps").isArray()) {
        return false;
    }
    for (const auto *key : {"categories", "featured", "recommended", "hiddenPackages"}) {
        const auto field = document.value(key);
        if (!field.isUndefined() && !field.isArray()) {
            return false;
        }
        for (const auto &item : field.toArray()) {
            if (item.toString().trimmed().isEmpty()) {
                return false;
            }
        }
    }
    QSet<QString> ids;
    for (const auto &item : document.value("apps").toArray()) {
        const auto row = item.toObject();
        const auto id = row.value("id").toString();
        if (!OpkgIndex::validPackageName(id) || ids.contains(id) ||
            (row.contains("minFirmware") &&
             !UnlockCatalog::firmwareValid(row.value("minFirmware").toString()))) {
            return false;
        }
        ids.insert(id);
    }
    return true;
}

QUrl artworkUrl(const QUrl &manifest, const QJsonValue &value)
{
    const QString path = value.toString().trimmed();
    if (path.isEmpty()) {
        return {};
    }
    auto url = manifest.resolved(QUrl(path, QUrl::StrictMode));
    if (url.isValid() && url.userInfo().isEmpty() &&
        ((manifest == bundledCatalog && url.scheme() == "qrc") ||
         ((url.scheme() == "http" || url.scheme() == "https") && !url.host().isEmpty()))) {
        return url;
    }
    return {};
}

QString sectionName(const QString &section)
{
    if (section.isEmpty()) {
        return QStringLiteral("Packages");
    }
    if (section == "utils") {
        return QStringLiteral("Utilities");
    }
    return section.left(1).toUpper() + section.mid(1);
}

QMap<QString, AppCatalog::App> feedApps(const AppFeeds::Indexes &indexes,
                                        const QSet<QString> &hidden)
{
    QMap<QString, AppCatalog::App> apps;
    for (auto index = indexes.cbegin(); index != indexes.cend(); ++index) {
        for (const auto &pkg : index->packages) {
            if (hidden.contains(pkg.name) || pkg.name == AppCatalog::KOReaderId) {
                continue;
            }
            auto &app = apps[pkg.name];
            if (app.id.isEmpty()) {
                app.id = pkg.name;
                app.name = pkg.name;
                app.description = pkg.description;
                app.category = sectionName(pkg.section);
            }
            const auto existing = app.versions.find(index.key());
            if (existing == app.versions.end()) {
                app.platforms.append(index.key());
                app.versions.insert(index.key(), pkg.version);
            } else if (existing.value() != pkg.version) {
                existing.value().clear();
            }
        }
    }
    return apps;
}
} // namespace

AppCatalog::AppCatalog()
{
    const auto overrideUrl = qEnvironmentVariable("OXYGEN_STORE_URL");
    m_storeUrl = overrideUrl.isEmpty() ? bundledCatalog : QUrl(overrideUrl, QUrl::StrictMode);
    connect(&m_feeds, &AppFeeds::indexesChanged, this, &AppCatalog::rebuild);
    connect(&m_feeds, &AppFeeds::statusChanged, this, &AppCatalog::statusChanged);
    QFile file(QStringLiteral(":/store/app-catalog.json"));
    setMetadata(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{}, bundledCatalog);
    QTimer::singleShot(0, this, &AppCatalog::refresh);
}

AppCatalog::~AppCatalog()
{
    cancelDownload(m_metadataReply, this);
}

void AppCatalog::refresh()
{
    if (loading()) {
        return;
    }
    if (m_storeUrl != bundledCatalog) {
        loadMetadata();
    }
    m_feeds.refresh();
}

void AppCatalog::loadMetadata()
{
    m_metadataError.clear();
    if (!m_storeUrl.isValid() || m_storeUrl.host().isEmpty() || !m_storeUrl.userInfo().isEmpty() ||
        (m_storeUrl.scheme() != "http" && m_storeUrl.scheme() != "https")) {
        m_metadataError = tr("The app catalogue URL is invalid.");
        emit statusChanged();
        return;
    }
    QNetworkRequest request(m_storeUrl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::SameOriginRedirectPolicy);
    m_metadataReply = m_network.get(request);
    QTimer::singleShot(10000, m_metadataReply.data(), &QNetworkReply::abort);
    readDownload(m_metadataReply,
                 this,
                 metadataLimit,
                 [this](QNetworkReply *reply, const QByteArray &bytes) {
                     if (reply->error() == QNetworkReply::NoError &&
                         reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() ==
                             200 &&
                         bytes.size() <= metadataLimit) {
                         setMetadata(bytes, reply->url());
                     } else {
                         m_metadataError = tr("Could not load the app catalogue.");
                     }
                     emit statusChanged();
                 });
}

void AppCatalog::setMetadata(const QByteArray &bytes, const QUrl &source)
{
    const auto document = QJsonDocument::fromJson(bytes).object();
    if (source == m_artworkBase && document == m_metadata) {
        m_metadataError.clear();
        return;
    }
    if (validMetadata(document)) {
        m_metadata = document;
        m_artworkBase = source;
        m_metadataError.clear();
        rebuild();
    } else {
        m_metadataError = tr("The app catalogue contains invalid data.");
        if (m_metadata.isEmpty()) {
            rebuild();
        }
    }
}

void AppCatalog::rebuild()
{
    const auto hiddenNames = strings(m_metadata.value("hiddenPackages"));
    const QSet<QString> hidden(hiddenNames.cbegin(), hiddenNames.cend());
    auto apps = feedApps(m_feeds.indexes(), hidden);
    // KOReader is installed from its upstream archive and has no opkg record.
    if (!hidden.contains(KOReaderId)) {
        App reader;
        reader.id = KOReaderId;
        reader.name = QStringLiteral("KOReader");
        reader.category = QStringLiteral("Reading");
        reader.platforms = {Kindle5, KindlePW2, KindleHF};
        apps.insert(reader.id, reader);
    }
    const auto featured = strings(m_metadata.value("featured"));
    const auto recommended = strings(m_metadata.value("recommended"));
    for (const auto &item : m_metadata.value("apps").toArray()) {
        const auto row = item.toObject();
        const auto id = row.value("id").toString();
        auto it = apps.find(id);
        if (it == apps.end()) {
            continue;
        }
        it->name = row.value("name").toString(it->name);
        it->description = row.value("description").toString(it->description);
        it->category = row.value("category").toString(it->category);
        it->minimumFirmware = row.value("minFirmware").toString();
        it->iconUrl = artworkUrl(m_artworkBase, row.value("icon"));
        it->logoUrl = artworkUrl(m_artworkBase, row.value("logo"));
        it->heroImage = artworkUrl(m_artworkBase, row.value("heroImage"));
        const auto color = row.value("heroColor").toString();
        if (QColor::isValidColorName(color)) {
            it->heroColor = color;
        }
        if (id == KOReaderId && row.contains("platforms")) {
            it->platforms = strings(row.value("platforms"));
        }
    }
    m_apps.clear();
    m_apps.reserve(apps.size());
    m_positions.clear();
    m_positions.reserve(apps.size());
    QStringList availableCategories;
    for (auto &app : apps) {
        m_positions.insert(app.id, m_apps.size());
        app.featuredOrder = featured.indexOf(app.id) + 1;
        app.recommendedOrder = recommended.indexOf(app.id) + 1;
        if (!availableCategories.contains(app.category)) {
            availableCategories.append(app.category);
        }
        m_apps.append(std::move(app));
    }
    m_categories.clear();
    for (const auto &category : strings(m_metadata.value("categories"))) {
        if (availableCategories.removeOne(category)) {
            m_categories.append(category);
        }
    }
    availableCategories.sort(Qt::CaseInsensitive);
    m_categories.append(availableCategories);
    emit changed();
}

QString AppCatalog::error() const
{
    const auto feedsError = m_feeds.error();
    if (feedsError.isEmpty() || m_metadataError.isEmpty()) {
        return m_metadataError + feedsError;
    }
    return m_metadataError + ' ' + feedsError;
}

QString AppCatalog::App::version(const QString &platform) const
{
    if (!platform.isEmpty() || versions.isEmpty()) {
        return versions.value(platform);
    }
    const auto &first = versions.first();
    for (const auto &value : versions) {
        if (value != first) {
            return {};
        }
    }
    return first;
}

const AppCatalog::App *AppCatalog::find(const QString &id) const
{
    const auto position = m_positions.constFind(id);
    return position == m_positions.cend() ? nullptr : &m_apps.at(position.value());
}

QStringList AppCatalog::packageNames(const QString &platform) const
{
    QStringList names;
    const auto &indexes = m_feeds.indexes();
    const auto index = indexes.constFind(platform);
    if (index != indexes.cend()) {
        names.reserve(index->packages.size());
        for (const auto &pkg : index->packages) {
            names.append(pkg.name);
        }
        names.removeDuplicates();
    }
    return names;
}

bool AppCatalog::isSupportedPlatform(const QString &platform)
{
    return platform == Kindle5 || platform == KindlePW2 || platform == KindleHF;
}

bool AppCatalog::platformDependsOnFirmware(const QString &model)
{
    static const QStringList models{"PW2",
                                    "KT2",
                                    "PW3",
                                    "KV",
                                    "KOA",
                                    "KT3",
                                    "KOA2",
                                    "PW4",
                                    "KT4",
                                    "KOA3",
                                    "PW5",
                                    "KT5",
                                    "KS",
                                    "KT6",
                                    "PW6",
                                    "KS2",
                                    "CS"};
    return models.contains(model);
}

QString AppCatalog::platformForDevice(const QString &model, const QString &firmware)
{
    if (model == "K4" || model == "K4B" || model == "KT" || model == "PW") {
        return Kindle5;
    }
    if (!platformDependsOnFirmware(model) || !UnlockCatalog::firmwareValid(firmware)) {
        return {};
    }
    return QVersionNumber::fromString(firmware) >= QVersionNumber(5, 16, 3) ? KindleHF : KindlePW2;
}
