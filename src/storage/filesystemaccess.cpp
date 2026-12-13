#include "filesystemaccess.h"

#include "storagepath.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStorageInfo>

#include <filesystem>
#ifdef Q_OS_WIN
#include <QRegularExpression>
#else
#include <sys/statvfs.h>
#endif

namespace
{
void require(bool condition, const char *message)
{
    if (!condition) {
        throw StorageFailure{QCoreApplication::translate("FilesystemAccess", message)};
    }
}

StorageEntry entry(const QFileInfo &file, const QString &path)
{
    require(!file.isSymLink() && (!file.exists() || file.isFile() || file.isDir()),
            QT_TRANSLATE_NOOP("FilesystemAccess",
                              "Storage contains an unsupported file type or symbolic link."));
    auto kind = StorageEntry::Kind::Missing;
    if (file.exists()) {
        kind = file.isDir() ? StorageEntry::Kind::Directory : StorageEntry::Kind::File;
    }
    return {path, kind, file.size(), {}, file.lastModified().toMSecsSinceEpoch()};
}

} // namespace

void FilesystemAccess::copyContents(QIODevice &source,
                                    QFileDevice &target,
                                    qint64 size,
                                    const TransferProgress &progress)
{
    qint64 completed = 0;
    while (completed < size) {
        m_context.check();
        const auto bytes = source.read(qMin(qint64(64 * 1024), size - completed));
        require(!bytes.isEmpty() && target.write(bytes) == bytes.size(),
                QT_TRANSLATE_NOOP("FilesystemAccess",
                                  "A storage write failed or the source file changed."));
        completed += bytes.size();
        if (progress) {
            progress(completed);
        }
    }
    m_context.check();
}

FilesystemAccess::FilesystemAccess(StorageBinding binding, StorageJobContext &context)
    : m_context(context), m_binding(std::move(binding))
{
    requireVolume();
}

void FilesystemAccess::requireVolume() const
{
    m_context.check();
    const QFileInfo root(m_binding.root);
    require(!m_binding.root.isEmpty() && root.isDir() && !root.isSymLink() &&
                root.canonicalFilePath() == m_binding.root,
            QT_TRANSLATE_NOOP("FilesystemAccess",
                              "The bound storage folder is unavailable or changed."));
    if (!m_binding.volume.isEmpty()) {
        const QStorageInfo volume(m_binding.root);
        require(volume.isValid() && volume.isReady() && !volume.isRoot() &&
                    volume.device() == m_binding.volume &&
                    QFileInfo(volume.rootPath()).canonicalFilePath() == m_binding.root,
                QT_TRANSLATE_NOOP("FilesystemAccess",
                                  "The selected Kindle storage changed. Reconnect it and retry."));
    }
}

QString FilesystemAccess::resolve(const QString &path) const
{
    requireVolume();
    if (path.isEmpty() || path == ".") {
        return m_binding.root;
    }
    require(StoragePath::isRelative(path),
            QT_TRANSLATE_NOOP("FilesystemAccess", "The storage path is unsafe."));
    auto target = m_binding.root;
    for (const auto &part : path.split('/')) {
#ifdef Q_OS_WIN
        static const QRegularExpression invalid(QStringLiteral(R"([<>:"|?*\x00-\x1f]|[. ]$)"));
        static const QRegularExpression device(
            QStringLiteral(R"(\A(?:CON|PRN|AUX|NUL|COM[0-9¹²³]|LPT[0-9¹²³])(?:\..*)?\z)"),
            QRegularExpression::CaseInsensitiveOption);
        require(!invalid.match(part).hasMatch() && !device.match(part).hasMatch(),
                QT_TRANSLATE_NOOP("FilesystemAccess", "The storage path is unsafe."));
#endif
        target += '/' + part;
        require(!QFileInfo(target).isSymLink(),
                QT_TRANSLATE_NOOP("FilesystemAccess",
                                  "A storage folder is unavailable or contains a symbolic link."));
    }
    return target;
}

StorageCapacity FilesystemAccess::capacity()
{
    requireVolume();
#ifdef Q_OS_WIN
    const QStorageInfo volume(m_binding.root);
    require(volume.isValid() && volume.isReady(),
            QT_TRANSLATE_NOOP("FilesystemAccess", "Available storage could not be read reliably."));
    return {volume.bytesAvailable(), volume.bytesTotal(), !volume.isReadOnly()};
#else
    // QStorageInfo can resolve macOS Data-volume firmlinks to the read-only system volume.
    struct statvfs volume{};
    require(::statvfs(QFile::encodeName(m_binding.root).constData(), &volume) == 0,
            QT_TRANSLATE_NOOP("FilesystemAccess", "Available storage could not be read reliably."));
    return {qint64(volume.f_bavail * volume.f_frsize),
            qint64(volume.f_blocks * volume.f_frsize),
            !(volume.f_flag & ST_RDONLY)};
#endif
}

StorageEntry FilesystemAccess::stat(const QString &path)
{
    return entry(QFileInfo(resolve(path)), path);
}

QList<StorageEntry> FilesystemAccess::list(const QString &path)
{
    const auto directory = resolve(path);
    require(QFileInfo(directory).isDir(),
            QT_TRANSLATE_NOOP("FilesystemAccess", "A storage path is not a directory."));
    QList<StorageEntry> result;
    for (const auto &file : QDir(directory).entryInfoList(QDir::AllEntries | QDir::Hidden |
                                                          QDir::System | QDir::NoDotAndDotDot)) {
        m_context.check();
        result.append(entry(
            file, path.isEmpty() || path == "." ? file.fileName() : path + '/' + file.fileName()));
    }
    return result;
}

QByteArray FilesystemAccess::read(const QString &path, qint64 maximumBytes)
{
    QFile file(resolve(path));
    require(maximumBytes >= 0 && QFileInfo(file).isFile() && file.size() <= maximumBytes &&
                file.open(QIODevice::ReadOnly),
            QT_TRANSLATE_NOOP("FilesystemAccess",
                              "The required storage file is missing, unsafe or too large."));
    const auto bytes = file.read(maximumBytes);
    m_context.check();
    require(
        file.error() == QFileDevice::NoError && bytes.size() == file.size(),
        QT_TRANSLATE_NOOP("FilesystemAccess", "The storage file could not be read completely."));
    return bytes;
}

void FilesystemAccess::mkdir(const QString &path)
{
    const QFileInfo folder(resolve(path));
    std::error_code error;
    std::filesystem::create_directories(folder.filesystemFilePath(), error);
    if (!error) {
        return;
    }

    const auto reason = QString::fromLocal8Bit(error.message().c_str());
    auto message = QCoreApplication::translate(
                       "FilesystemAccess", "Could not create the folder “%1” on your Kindle. %2")
                       .arg(path, reason);
#ifdef Q_OS_MACOS
    if (!m_binding.volume.isEmpty() &&
        (error == std::errc::operation_not_permitted || error == std::errc::permission_denied)) {
        message += '\n';
        message += QCoreApplication::translate(
            "FilesystemAccess",
            "In System Settings → Privacy & Security → Files & Folders, check Removable Volumes "
            "for Oxygen or the app that launched it.");
    }
#endif
    throw StorageFailure{message};
}

void FilesystemAccess::write(const QString &path,
                             QIODevice &source,
                             qint64 size,
                             ReplaceMode mode,
                             TransferProgress progress)
{
    const auto target = resolve(path);
    require(!path.isEmpty() && path != "." && size >= 0 &&
                (!QFileInfo::exists(target) || QFileInfo(target).isFile()),
            QT_TRANSLATE_NOOP("FilesystemAccess", "The storage write is invalid."));
    const auto space = capacity();
    require(space.writable && size <= space.available,
            QT_TRANSLATE_NOOP("FilesystemAccess",
                              "There is not enough writable storage for this file."));
    mkdir(QFileInfo(path).path());
    constexpr auto openError =
        QT_TRANSLATE_NOOP("FilesystemAccess", "The storage file could not be opened for writing.");
    constexpr auto saveError =
        QT_TRANSLATE_NOOP("FilesystemAccess", "The storage file could not be saved.");
    if (mode == ReplaceMode::CreateOnly) {
        QFile file(target);
        require(file.open(QIODevice::WriteOnly | QIODevice::NewOnly), openError);
        auto cleanup = qScopeGuard([&] { file.remove(); });
        copyContents(source, file, size, progress);
        requireVolume();
        require(file.flush(), saveError);
        cleanup.dismiss();
        return;
    }
    QSaveFile replacement(target);
    require(replacement.open(QIODevice::WriteOnly), openError);
    copyContents(source, replacement, size, progress);
    requireVolume();
    require(replacement.commit(), saveError);
}

void FilesystemAccess::remove(const StorageEntry &expected)
{
    const auto target = resolve(expected.path);
    require(!expected.path.isEmpty() && expected.path != "." && expected.exists(),
            QT_TRANSLATE_NOOP("FilesystemAccess", "Only a specific storage entry can be removed."));
    const QFileInfo file(target);
    require(expected.directory() ? (file.isDir() && QDir().rmdir(target))
                                 : (file.isFile() && QFile::remove(target)),
            QT_TRANSLATE_NOOP("FilesystemAccess", "The storage entry could not be removed."));
}
