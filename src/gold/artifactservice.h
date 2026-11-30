#ifndef OXYGEN_ARTIFACTSERVICE_H
#define OXYGEN_ARTIFACTSERVICE_H
#include "agentclient.h"
#include "koreaderdownload.h"
#include "packagemirror.h"

#include <QObject>

class QTemporaryDir;

// Main-thread network and HTTP resources. Device jobs await their completion
// without moving Qt's shared HTTP listener across threads.
class ArtifactService final : public QObject
{
  public:
    using Prepared = std::function<void(PreparedApps, QString)>;
    using Done = std::function<void(QString)>;
    explicit ArtifactService(QObject *parent = nullptr);
    ~ArtifactService() override;
    void prepare(const QStringList &apps,
                 const QString &platform,
                 const QString &upstream,
                 const QString &directory,
                 const QStringList &sdkPackages,
                 Prepared done);
    void fetch(const QString &address,
               const QString &path,
               Done done,
               bool allowHttp = false,
               qint64 limit = 64LL * 1024 * 1024);
    QString servePackages(const QString &session);
    void stopServing();
    void stop();
    std::function<void(QString)> progress;

  private:
    struct SdkFile {
        QString url, path, message;
        qint64 size = 0;
        QString digest;
        QString verify() const;
    };

    void finishPart(const QString &error = {});
    void downloadSdk(const QString &platform, const QString &upstream, const QStringList &packages);
    void downloadNextSdkFile();
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_payloadReply;
    PackageMirror m_packages;
    KOReaderDownload m_reader;
    PreparedApps m_prepared;
    Prepared m_done;
    std::unique_ptr<QTemporaryDir> m_sdkTemporary;
    QList<SdkFile> m_sdkFiles;
    int m_pending = 0;
};
#endif
