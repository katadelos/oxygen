#ifndef OXYGEN_PACKAGEMIRROR_H
#define OXYGEN_PACKAGEMIRROR_H

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkReply;
class QHttpServerRequest;
class QHttpServerResponder;
struct PackageCatalogue;

// A session-scoped package feed served through SSH's loopback-only USB tunnel.
// Qt owns asynchronous requests and HTTP delivery; the catalogue is parsed once per refresh.
class PackageMirror : public QObject
{
    Q_OBJECT
  public:
    struct Download {
        QString name, filename, version, digest;
        qint64 size = 0;
    };

    explicit PackageMirror(QObject *parent = nullptr);
    ~PackageMirror() override;
    using Prepared = std::function<void(QStringList, QString)>;
    void prepare(const QString &platform, const QString &upstreamUrl, Prepared done);
    QString start(const QString &session);
    void stop();
    Download package(const QString &name) const;
  signals:
    void progress(const QString &message);

  private:
    void refresh(const QString &platform, const QUrl &root, Prepared done);
    void receive(const QHttpServerRequest &request, QHttpServerResponder &&responder);
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QElapsedTimer m_catalogueAge;
    std::unique_ptr<PackageCatalogue> m_catalogue;
    QString m_prefix;
    int m_activePackages = 0;
};

#endif
