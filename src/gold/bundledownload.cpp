#include "bundledownload.h"

#include "agentstatus.h"
#include "bundlecatalog.h"
#include "goldfiles.h"
#include "storage/storageaccess.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>

#include <archive.h>
#include <archive_entry.h>
#include <memory>

namespace
{
constexpr qint64 catalogLimit = 1024LL * 1024;
constexpr qint64 archiveLimit = 256LL * 1024 * 1024;
constexpr qint64 extractedLimit = 512LL * 1024 * 1024;
constexpr int entryLimit = 10000;

struct ArchiveSpec {
    QString directory;
    QString digest;
    qint64 size;
};

[[noreturn]] void fail(const QString &message)
{
    throw StorageFailure{message};
}

ArchiveSpec archiveSpec(const QJsonObject &catalog, const QString &directory)
{
    static const QRegularExpression pathPattern("^[A-Za-z0-9._/-]+$");
    static const QRegularExpression digestPattern("^[0-9a-f]{64}$");
    const auto metadata = catalog.value("archives").toObject().value(directory).toObject();
    const auto digest = metadata.value("sha256").toString();
    const auto size = metadata.value("size").toInteger();
    if (!GoldFiles::relativePath(directory) || !pathPattern.match(directory).hasMatch() ||
        !digestPattern.match(digest).hasMatch() || size <= 0 || size > archiveLimit) {
        fail("The bundle catalog has invalid archive metadata for " + directory + '.');
    }
    return {directory, digest, size};
}

bool verified(const QString &path, const ArchiveSpec &spec)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() != spec.size) {
        return false;
    }
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) &&
           file.error() == QFileDevice::NoError &&
           QString::fromLatin1(hash.result().toHex()) == spec.digest;
}

void writeArchiveFile(archive *reader, const QString &path, qint64 size)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        fail("Could not save an extracted bundle file.");
    }
    QByteArray buffer(65536, '\0');
    qint64 written = 0;
    while (true) {
        const auto bytes = archive_read_data(reader, buffer.data(), buffer.size());
        if (bytes == 0) {
            break;
        }
        if (bytes < 0 || bytes > size - written || file.write(buffer.constData(), bytes) != bytes) {
            fail("The bundle ZIP contains an incomplete file.");
        }
        written += bytes;
    }
    if (written != size || !file.flush()) {
        fail("The bundle ZIP contains an incomplete file.");
    }
}

void extractEntry(archive *reader,
                  archive_entry *entry,
                  const QString &directory,
                  QSet<QString> &paths,
                  qint64 &total)
{
    if (archive_entry_symlink(entry) || archive_entry_hardlink(entry)) {
        fail("The bundle ZIP contains an unsafe entry.");
    }
    QString name = QString::fromUtf8(archive_entry_pathname(entry));
    const bool isDirectory = archive_entry_filetype(entry) == AE_IFDIR;
    if (isDirectory && name.endsWith('/')) {
        name.chop(1);
    }
    if (!GoldFiles::relativePath(name) || paths.contains(name) ||
        (!isDirectory && archive_entry_filetype(entry) != AE_IFREG)) {
        fail("The bundle ZIP contains an unsafe or duplicate path.");
    }
    paths.insert(name);
    const QString targetPath = QDir(directory).filePath(name);
    if (isDirectory) {
        if (!QDir().mkpath(targetPath) || archive_read_data_skip(reader) != ARCHIVE_OK) {
            fail("Could not create a bundle directory.");
        }
        return;
    }
    const auto size = archive_entry_size(entry);
    if (!archive_entry_size_is_set(entry) || size < 0 || size > extractedLimit - total ||
        !QDir().mkpath(QFileInfo(targetPath).absolutePath())) {
        fail("The bundle ZIP exceeds its extraction limit.");
    }
    total += size;
    writeArchiveFile(reader, targetPath, size);
}

void extract(const QString &archivePath, const QString &directory)
{
    const std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(),
                                                                        archive_read_free);
    if (!reader || archive_read_support_format_zip(reader.get()) != ARCHIVE_OK ||
        archive_read_open_filename(
            reader.get(), QFile::encodeName(archivePath).constData(), 65536) != ARCHIVE_OK) {
        fail("The cached bundle ZIP could not be opened.");
    }
    QSet<QString> paths;
    archive_entry *entry = nullptr;
    qint64 total = 0;
    int count = 0;
    int status = ARCHIVE_OK;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        if (++count > entryLimit) {
            fail("The bundle ZIP contains too many entries.");
        }
        extractEntry(reader.get(), entry, directory, paths, total);
    }
    if (status != ARCHIVE_EOF || paths.isEmpty() ||
        archive_read_close(reader.get()) != ARCHIVE_OK) {
        fail("The bundle ZIP is incomplete or damaged.");
    }
}

void acquire(const QUrl &base,
             const ArchiveSpec &spec,
             const QString &cacheRoot,
             const QString &workRoot,
             const BundleDownload::Fetch &fetch,
             const BundleDownload::Progress &progress)
{
    const QString cached = QDir(cacheRoot).filePath(spec.digest + ".zip");
    if (!verified(cached, spec)) {
        if (QFileInfo::exists(cached) && !QFile::remove(cached)) {
            fail("Could not replace an invalid cached bundle ZIP.");
        }
        const QString partial = QDir(cacheRoot).filePath(
            spec.digest + '-' + QUuid::createUuid().toString(QUuid::Id128) + ".part");
        progress("Downloading " + spec.directory + "…");
        try {
            const QString name = spec.directory + '-' + spec.digest + ".zip";
            fetch(base.resolved(QUrl(name)).toString(), partial, spec.size);
            if (!verified(partial, spec) || !QFile::rename(partial, cached)) {
                fail("The downloaded bundle ZIP does not match the catalog.");
            }
        } catch (...) {
            QFile::remove(partial);
            throw;
        }
    } else {
        progress("Using cached " + spec.directory + "…");
    }
    extract(cached, QDir(workRoot).filePath(spec.directory));
}
} // namespace

QString BundleDownload::urlError(const QString &address)
{
    if (address.isEmpty()) {
        return QCoreApplication::translate("BundleDownload",
                                           "Set the bundle server URL in Settings → Advanced.");
    }
    const QUrl url(address, QUrl::StrictMode);
    const QHostAddress host(url.host());
    const bool local = url.scheme() == "http" &&
                       (url.host() == "localhost" || host.isLoopback() ||
                        (host.isInSubnet(QHostAddress("192.168.1.0"), 24) &&
                         url.port(80) == 80 &&
                         (url.path() == "/oxygen-bundles" || url.path() == "/oxygen-bundles/")));
    if (!url.isValid() || (url.scheme() != "https" && !local) || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()) {
        return QCoreApplication::translate(
            "BundleDownload", "Use HTTPS, loopback HTTP, or the local Oxygen feed URL.");
    }
    return {};
}

std::unique_ptr<QTemporaryDir> BundleDownload::prepare(const SetupRequest &request,
                                                       const QString &dataRoot,
                                                       const Fetch &fetch,
                                                       const Progress &progress)
{
    if (const auto error = urlError(request.bundleUrl); !error.isEmpty()) {
        fail(error);
    }
    QUrl base(request.bundleUrl, QUrl::StrictMode);
    if (!base.path().endsWith('/')) {
        base.setPath(base.path() + '/');
    }
    auto work = std::make_unique<QTemporaryDir>();
    if (!work->isValid()) {
        fail("Could not create a temporary bundle directory.");
    }
    progress("Downloading the bundle catalog…");
    fetch(base.resolved(QUrl("catalog.json")).toString(),
          QDir(work->path()).filePath("catalog.json"),
          catalogLimit);
    const auto catalog = BundleCatalog::load(work->path());
    QString error;
    const auto rule =
        BundleCatalog::match(catalog, request.method, request.model, request.firmware, error);
    if (!error.isEmpty()) {
        fail(error);
    }
    const QString abi = rule.value("abi").toString(rule.value("platform").toString());
    const QString shared = catalog.value("abis").toObject().value(abi).toString();
    const QString unlock = rule.value("directory").toString();
    const QString cacheRoot = QDir(dataRoot).filePath("bundles");
    if (!QDir().mkpath(cacheRoot)) {
        fail("Could not create the bundle ZIP cache.");
    }
    acquire(base, archiveSpec(catalog, shared), cacheRoot, work->path(), fetch, progress);
    acquire(base, archiveSpec(catalog, unlock), cacheRoot, work->path(), fetch, progress);
    return work;
}
