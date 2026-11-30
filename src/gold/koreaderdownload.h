#ifndef OXYGEN_KOREADERDOWNLOAD_H
#define OXYGEN_KOREADERDOWNLOAD_H

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>

#include <memory>

class QNetworkReply;
class QTemporaryDir;

// Downloads and verifies the original Kindle ZIP from an official KOReader release.
class KOReaderDownload : public QObject
{
    Q_OBJECT
  public:
    explicit KOReaderDownload(QObject *parent = nullptr);
    void start(const QString &platform, const QString &directory);
    void cancel();
  signals:
    void progress(const QString &message);
    void
    ready(const QString &archive, const QString &version, const QString &digest, qint64 unpacked);
    void failed(const QString &message);

  private:
    void discardCached(const QUrl &url, const QUrl &resolvedUrl);
    void request(const QUrl &url, bool metadata);
    void readRelease(const QByteArray &data, const QUrl &url, const QUrl &resolvedUrl);
    void downloadArchive(const QUrl &url);
    void checkArchive(const QUrl &url, const QUrl &resolvedUrl);
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QString m_platform, m_directory, m_version, m_digest;
    qint64 m_size = 0;
    std::shared_ptr<QTemporaryDir> m_temporary;
};

#endif
