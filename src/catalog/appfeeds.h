#ifndef OXYGEN_APPFEEDS_H
#define OXYGEN_APPFEEDS_H

#include "opkgindex.h"

#include <QMap>
#include <QNetworkAccessManager>
#include <QStringList>

class AppFeeds : public QObject
{
    Q_OBJECT
  public:
    struct Index {
        QByteArray bytes;
        QList<OpkgIndex::Package> packages;
        QByteArray etag;
    };

    using Indexes = QMap<QString, Index>;

    explicit AppFeeds(QObject *parent = nullptr);
    ~AppFeeds() override;

    void refresh();

    bool loading() const { return m_cache == Cache::Reading || !m_pending.isEmpty(); }

    QString error() const;

    const Indexes &indexes() const { return m_indexes; }

  signals:
    void indexesChanged();
    void statusChanged();

  private:
    enum class Cache : quint8 {
        Unread,
        Reading,
        Ready
    };
    void requestIndexes();
    void updateIndex(const QString &platform, QByteArray bytes, QByteArray etag);
    void finishIndex(const QString &platform, const QString &error);

    QNetworkAccessManager m_network;
    // Each platform stays pending until its download and any cache work have finished.
    QMap<QString, QPointer<QNetworkReply>> m_pending;
    Indexes m_indexes;
    const QUrl m_root;
    const QString m_cacheDirectory;
    QStringList m_failed;
    Cache m_cache = Cache::Unread;
};

#endif
