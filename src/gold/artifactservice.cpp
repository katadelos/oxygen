#include "artifactservice.h"

#include "appcatalog.h"
#include "downloadreply.h"
#include "goldfiles.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QTemporaryDir>

ArtifactService::ArtifactService(QObject *parent) : QObject(parent)
{
    connect(&m_reader, &KOReaderDownload::failed, this, &ArtifactService::finishPart);
    connect(&m_reader,
            &KOReaderDownload::ready,
            this,
            [this](const QString &archive,
                   const QString &version,
                   const QString &digest,
                   qint64 unpacked) {
                m_prepared.readerArchive = archive;
                m_prepared.readerVersion = version;
                m_prepared.readerDigest = digest;
                m_prepared.readerUnpacked = unpacked;
                finishPart();
            });
    const auto report = [this](const QString &message) {
        if (progress) {
            progress(message);
        }
    };
    connect(&m_reader, &KOReaderDownload::progress, this, report);
    connect(&m_packages, &PackageMirror::progress, this, report);
}

ArtifactService::~ArtifactService()
{
    stop();
}

void ArtifactService::stop()
{
    m_done = {};
    m_sdkFiles.clear();
    cancelDownload(m_payloadReply, this);
    m_reader.cancel();
    stopServing();
    m_prepared = {};
    m_sdkTemporary.reset();
}

void ArtifactService::stopServing()
{
    m_packages.stop();
}

void ArtifactService::prepare(const QStringList &apps,
                              const QString &platform,
                              const QString &upstream,
                              const QString &directory,
                              const QStringList &sdkPackages,
                              Prepared done)
{
    stop();
    m_done = std::move(done);
    if (PreparedApps::readerOnly(apps, sdkPackages)) {
        m_pending = 1;
        m_reader.start(platform, directory);
        return;
    }
    const bool reader = apps.contains(AppCatalog::KOReaderId);
    // The catalogue and its SDK downloads form one task. KOReader can run alongside it.
    m_pending = reader ? 2 : 1;
    if (!sdkPackages.isEmpty()) {
        QDir().mkpath(directory);
        m_sdkTemporary = std::make_unique<QTemporaryDir>(QDir(directory).filePath("sdk-XXXXXX"));
        if (!m_sdkTemporary->isValid()) {
            finishPart(tr("Could not create a folder for SDK downloads."));
            return;
        }
        m_prepared.sdkDirectory = m_sdkTemporary->path();
    }
    m_packages.prepare(
        platform,
        upstream,
        [this, platform, upstream, sdkPackages](QStringList names, const QString &error) {
            m_prepared.availablePackages = std::move(names);
            if (!error.isEmpty() || sdkPackages.isEmpty()) {
                finishPart(error);
                return;
            }
            downloadSdk(platform, upstream, sdkPackages);
        });
    if (reader && m_done) {
        m_reader.start(platform, directory);
    }
}

void ArtifactService::finishPart(const QString &error)
{
    if (!m_done) {
        return;
    }
    --m_pending;
    if (error.isEmpty() && m_pending > 0) {
        return;
    }
    auto done = std::move(m_done);
    if (!error.isEmpty()) {
        stop();
    }
    done(m_prepared, error);
}

void ArtifactService::downloadSdk(const QString &platform,
                                  const QString &upstream,
                                  const QStringList &packages)
{
    const QDir sdk(m_prepared.sdkDirectory);
    m_sdkFiles.append({upstream + "bootstrap/" + platform + ".tar.gz",
                       sdk.filePath(GoldFiles::SdkArchive),
                       tr("Downloading the SDK bootstrap…"),
                       0,
                       {}});
    QByteArray rows;
    for (const auto &name : packages) {
        const auto package = m_packages.package(name);
        // Feed filenames are validated when the catalogue is parsed. SDK files also
        // need to be portable to filesystems which reserve the colon character.
        if (package.filename.isEmpty() || package.filename.contains(':')) {
            finishPart(tr("The package feed is missing setup package %1.").arg(name));
            return;
        }
        rows += (name + '\t' + package.filename + '\t' + package.version + '\n').toUtf8();
        m_sdkFiles.append({upstream + platform + '/' + package.filename,
                           sdk.filePath(package.filename),
                           tr("Downloading setup package %1…").arg(name),
                           package.size,
                           package.digest});
    }
    QFile list(sdk.filePath(GoldFiles::SdkPackageList));
    if (!list.open(QIODevice::WriteOnly | QIODevice::NewOnly) || list.write(rows) != rows.size() ||
        !list.flush()) {
        finishPart(tr("Could not save the SDK package list."));
        return;
    }
    downloadNextSdkFile();
}

QString ArtifactService::SdkFile::verify() const
{
    if (digest.isEmpty()) {
        return QFileInfo(path).size() > 0
                   ? QString()
                   : QCoreApplication::translate("ArtifactService::SdkFile",
                                                 "The SDK bootstrap download is empty.");
    }
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || file.size() != size || !hash.addData(&file) ||
        file.error() != QFileDevice::NoError || hash.result().toHex() != digest.toLatin1()) {
        return QCoreApplication::translate("ArtifactService::SdkFile",
                                           "A setup package did not match the package feed.");
    }
    return {};
}

void ArtifactService::downloadNextSdkFile()
{
    if (m_sdkFiles.isEmpty()) {
        finishPart();
        return;
    }
    const auto file = m_sdkFiles.takeFirst();
    if (progress) {
        progress(file.message);
    }
    fetch(file.url, file.path, [this, file](QString error) {
        if (error.isEmpty()) {
            error = file.verify();
        }
        if (error.isEmpty()) {
            downloadNextSdkFile();
        } else {
            finishPart(error);
        }
    });
}

void ArtifactService::fetch(const QString &address, const QString &path, Done done, qint64 limit)
{
    const QUrl url(address);
    if ((url.scheme() != "https" && url.scheme() != "http") || url.host().isEmpty() ||
        !url.userInfo().isEmpty()) {
        done(QCoreApplication::translate("PayloadTransfer",
                                         "The download URL is not a valid HTTPS address."));
        return;
    }
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        done(QCoreApplication::translate("PayloadTransfer",
                                         "The downloaded release could not be saved."));
        return;
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(DownloadTransferTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         url.scheme() == "http" ? QNetworkRequest::ManualRedirectPolicy
                                                : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Oxygen/0.1");
    auto *reply = m_network.get(request);
    m_payloadReply = reply;
    reply->setReadBufferSize(128LL * 1024);
    saveDownload(m_payloadReply,
                 this,
                 *file,
                 limit,
                 nullptr,
                 [file, done = std::move(done)](DownloadError failure, QNetworkReply *response) {
                     QString error;
                     switch (failure) {
                     case DownloadError::TooLarge:
                         error = QCoreApplication::translate(
                             "PayloadTransfer", "The download exceeds the allowed size.");
                         break;
                     case DownloadError::Write:
                         error = QCoreApplication::translate(
                             "PayloadTransfer", "The downloaded release could not be saved.");
                         break;
                     case DownloadError::Network:
                         error = response->errorString();
                         break;
                     case DownloadError::Flush:
                         error = file->errorString();
                         break;
                     case DownloadError::None:
                         break;
                     }
                     file->close();
                     done(error);
                 });
}

QString ArtifactService::servePackages(const QString &session)
{
    return m_packages.start(session);
}
