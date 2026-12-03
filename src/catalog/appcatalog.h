#ifndef OXYGEN_APPCATALOG_H
#define OXYGEN_APPCATALOG_H

#include "appfeeds.h"

#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QUrl>

class AppCatalog : public QObject
{
    Q_OBJECT
  public:
    static constexpr QLatin1StringView KOReaderId{"koreader"};
    static constexpr QLatin1StringView Kindle5{"kindle5"};
    static constexpr QLatin1StringView KindlePW2{"kindlepw2"};
    static constexpr QLatin1StringView KindleHF{"kindlehf"};

    struct App {
        QString id, name, description, category, minimumFirmware;
        QStringList platforms;
        QMap<QString, QString> versions;
        QUrl iconUrl, logoUrl, heroImage;
        QString heroColor;
        int featuredOrder = 0, recommendedOrder = 0;

        QString version(const QString &platform) const;
    };

    AppCatalog();
    ~AppCatalog() override;

    const QList<App> &entries() const { return m_apps; }

    const App *find(const QString &id) const;

    const QStringList &categories() const { return m_categories; }

    QStringList packageNames(const QString &platform) const;

    bool hasIndex(const QString &platform) const { return m_feeds.indexes().contains(platform); }

    bool loading() const { return !m_metadataReply.isNull() || m_feeds.loading(); }

    QString error() const;
    void refresh();

    static bool isSupportedPlatform(const QString &platform);
    static bool platformDependsOnFirmware(const QString &model);
    static QString platformForDevice(const QString &model, const QString &firmware);

  signals:
    void changed();
    void statusChanged();

  private:
    void loadMetadata();
    void setMetadata(const QByteArray &bytes, const QUrl &source);
    void rebuild();

    AppFeeds m_feeds;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_metadataReply;
    QUrl m_storeUrl, m_artworkBase;
    QJsonObject m_metadata;
    QString m_metadataError;
    QList<App> m_apps;
    QHash<QString, qsizetype> m_positions;
    QStringList m_categories;
};

#endif
