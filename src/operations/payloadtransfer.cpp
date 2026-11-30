#include "payloadtransfer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTemporaryDir>
#include <QTemporaryFile>

#include <archive.h>
#include <archive_entry.h>
#include <memory>

namespace
{
constexpr qint64 maximumDownload = 64LL * 1024 * 1024;
constexpr qint64 protectedLimit = 64LL * 1024;
constexpr qint64 chunkSize = 128LL * 1024;

QString translated(const char *message)
{
    return QCoreApplication::translate("PayloadTransfer", message);
}

[[noreturn]] void fail(const char *message)
{
    throw StorageFailure{translated(message)};
}

bool relativePath(const QString &path)
{
    return !path.isEmpty() && !path.contains(QChar::Null) && !path.contains('\\') &&
           !QDir::isAbsolutePath(path) && QDir::cleanPath(path) == path && path != "." &&
           path != ".." && !path.startsWith("../");
}

void requirePath(const QString &path)
{
    if (!relativePath(path)) {
        fail("The release contains an unsafe file path.");
    }
}

void report(StorageJobContext &context, qint64 completed, qint64 total, const QString &message)
{
    context.check();
    if (context.report) {
        context.report({completed, total, message});
    }
}

void validateContent(QFile &file, const QString &destination, bool allowEmpty)
{
    if (!file.seek(0)) {
        fail("The prepared file could not be read.");
    }
    const auto header = file.peek(68);
    if ((file.size() == 0 && !allowEmpty) ||
        (destination.endsWith(".azw3", Qt::CaseInsensitive) && header.mid(60, 8) != "BOOKMOBI") ||
        (destination.endsWith(".sh", Qt::CaseInsensitive) && !header.startsWith("#!"))) {
        fail("The file does not match its release recipe.");
    }
}

void writeFile(StorageAccess &storage,
               StorageJobContext &context,
               QFile &source,
               const QString &destination,
               bool allowEmpty,
               bool replaceExisting)
{
    context.check();
    requirePath(destination);
    if (!source.seek(0) || (source.size() == 0 && !allowEmpty)) {
        fail("The prepared file is empty or unreadable.");
    }
    auto mode = StorageAccess::ReplaceMode::ReplaceFile;
    if (!replaceExisting) {
        if (source.size() > protectedLimit) {
            fail("A protected bundle file exceeds its size limit.");
        }
        const auto existing = storage.stat(destination);
        if (existing.exists()) {
            if (!existing.file() || existing.size != source.size() ||
                storage.read(destination, protectedLimit) != source.readAll()) {
                throw StorageFailure{translated("An existing %1 must be moved aside before setup.")
                                         .arg(destination)};
            }
            return;
        }
        mode = StorageAccess::ReplaceMode::CreateOnly;
    }
    const auto parent = QFileInfo(destination).path();
    if (parent != ".") {
        storage.mkdir(parent);
    }
    storage.write(destination, source, source.size(), mode, [&](qint64 completed) {
        report(context, completed, source.size(), translated("Copying %1…").arg(destination));
    });
}

void extractMember(archive *reader, archive_entry *entry, QFile &target, StorageJobContext &context)
{
    if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_symlink(entry) ||
        archive_entry_hardlink(entry) || !archive_entry_size_is_set(entry)) {
        fail("A requested archive member is not a regular file.");
    }
    QByteArray buffer(chunkSize, '\0');
    qint64 copied = 0;
    while (true) {
        context.check();
        const auto count = archive_read_data(reader, buffer.data(), buffer.size());
        if (count == 0) {
            break;
        }
        if (count < 0 || count > archive_entry_size(entry) - copied ||
            target.write(buffer.constData(), count) != count) {
            fail("An archive member could not be extracted completely.");
        }
        copied += count;
    }
    if (copied != archive_entry_size(entry)) {
        fail("An archive member has an unexpected length.");
    }
}

QHash<QString, QString>
extract(QFile &source, const Payload &payload, const QString &directory, StorageJobContext &context)
{
    QHash<QString, QString> requested;
    for (const auto &entry : payload.entries) {
        requirePath(entry.source);
        requested.insert(entry.source, entry.destination);
    }
    const std::unique_ptr<archive, decltype(&archive_read_free)> reader(archive_read_new(),
                                                                        archive_read_free);
    if (!reader) {
        fail("Could not open the release archive.");
    }
    archive_read_support_format_zip(reader.get());
    if (!source.flush() ||
        archive_read_open_filename(reader.get(),
                                   QFile::encodeName(source.fileName()).constData(),
                                   chunkSize) != ARCHIVE_OK) {
        fail("Could not open the release archive.");
    }
    QHash<QString, QString> extracted;
    archive_entry *entry = nullptr;
    int count = 0;
    qint64 total = 0;
    int status = ARCHIVE_OK;
    while ((status = archive_read_next_header(reader.get(), &entry)) == ARCHIVE_OK) {
        context.check();
        const auto name = QString::fromUtf8(archive_entry_pathname(entry));
        if (++count > 10000) {
            fail("The archive contains too many members.");
        }
        if (!requested.contains(name)) {
            if (archive_read_data_skip(reader.get()) != ARCHIVE_OK) {
                fail("The release archive is damaged.");
            }
            continue;
        }
        const auto size = archive_entry_size(entry);
        if (size < 0 || size > maximumDownload - total || extracted.contains(name)) {
            fail("The requested archive files have invalid sizes or duplicate entries.");
        }
        total += size;
        const auto path = QDir(directory).filePath(QString::number(extracted.size()));
        QFile target(path);
        if (!target.open(QIODevice::ReadWrite | QIODevice::NewOnly)) {
            fail("An extracted release file could not be saved.");
        }
        extractMember(reader.get(), entry, target, context);
        validateContent(target, requested.value(name), false);
        extracted.insert(name, path);
    }
    if (status != ARCHIVE_EOF || extracted.size() != requested.size()) {
        fail("The release archive is incomplete or damaged.");
    }
    if (archive_read_close(reader.get()) != ARCHIVE_OK) {
        fail("The release archive is damaged.");
    }
    return extracted;
}

void validateLocal(const StagedFile &file)
{
    const QFileInfo root(file.localRoot);
    const QFileInfo source(file.source);
    const auto canonicalRoot = root.canonicalFilePath();
    if (!root.isDir() || root.isSymLink() || canonicalRoot.isEmpty() || !source.isFile() ||
        source.isSymLink() || !source.canonicalFilePath().startsWith(canonicalRoot + '/')) {
        fail("The local bundle file is missing or outside its bundle directory.");
    }
}

void appendLine(StorageAccess &storage,
                StorageJobContext &context,
                QFile &source,
                const QString &destination)
{
    QByteArray contents;
    if (storage.stat(destination).exists()) {
        contents = storage.read(destination, protectedLimit);
    }
    const auto line = source.readAll().trimmed();
    if (!contents.split('\n').contains(line)) {
        if (!contents.isEmpty() && !contents.endsWith('\n')) {
            contents += '\n';
        }
        contents += line + '\n';
    }
    QTemporaryFile merged;
    if (!merged.open() || merged.write(contents) != contents.size()) {
        fail("Could not prepare the Supernet public keys.");
    }
    writeFile(storage, context, merged, destination, false, true);
}

} // namespace

void PayloadTransfer::copyPayloads(StorageAccess &storage,
                                   StorageJobContext &context,
                                   const QList<Payload> &payloads,
                                   const Acquire &provider)
{
    for (const auto &payload : payloads) {
        report(context, 0, 0, translated("Preparing release files…"));
        QTemporaryFile source;
        if (!source.open()) {
            fail("A temporary release file could not be created.");
        }
        provider(payload, source, context);
        context.check();
        if (source.size() > maximumDownload) {
            fail("The download exceeds the allowed size.");
        }
        if (payload.entries.isEmpty()) {
            validateContent(source, payload.destination, false);
            writeFile(storage, context, source, payload.destination, false, true);
            continue;
        }
        const QTemporaryDir directory;
        if (!directory.isValid()) {
            fail("A temporary extraction directory could not be created.");
        }
        const auto extracted = extract(source, payload, directory.path(), context);
        for (const auto &entry : payload.entries) {
            QFile file(extracted.value(entry.source));
            if (!file.open(QIODevice::ReadOnly)) {
                fail("An extracted release file could not be read.");
            }
            writeFile(storage, context, file, entry.destination, false, true);
        }
    }
}

void PayloadTransfer::stageFiles(StorageAccess &storage,
                                 StorageJobContext &context,
                                 const QList<StagedFile> &files)
{
    for (const auto &file : files) {
        context.check();
        validateLocal(file);
        QFile source(file.source);
        if (!source.open(QIODevice::ReadOnly)) {
            fail("A local bundle file could not be opened for transfer.");
        }
        for (const auto &directory : file.directories) {
            storage.mkdir(directory);
        }
        if (file.appendLines) {
            appendLine(storage, context, source, file.destination);
        } else {
            writeFile(
                storage, context, source, file.destination, file.allowEmpty, file.replaceExisting);
        }
    }
}
