#include "payloadtransfer.h"

#include "storage/storagepath.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>

namespace
{
constexpr qint64 protectedLimit = 64LL * 1024;

void report(StorageJobContext &context, qint64 completed, qint64 total, const QString &message)
{
    context.check();
    if (context.report) {
        context.report({completed, total, message});
    }
}

void writeFile(StorageAccess &storage,
               StorageJobContext &context,
               QIODevice &source,
               const QString &destination,
               bool allowEmpty)
{
    context.check();
    const auto size = source.size();
    if (!source.seek(0) || (size == 0 && !allowEmpty)) {
        throw StorageFailure{QCoreApplication::translate(
            "PayloadTransfer", "The prepared file is empty or unreadable.")};
    }
    const auto parent = QFileInfo(destination).path();
    if (parent != ".") {
        storage.mkdir(parent);
    }
    storage.write(
        destination, source, size, StorageAccess::ReplaceMode::ReplaceFile, [&](qint64 completed) {
            report(context,
                   completed,
                   size,
                   QCoreApplication::translate("PayloadTransfer", "Copying %1…").arg(destination));
        });
}

void validateFile(const StagedFile &file)
{
    if (!StoragePath::isRelative(file.destination)) {
        throw StorageFailure{QCoreApplication::translate(
            "PayloadTransfer", "The release contains an unsafe file path.")};
    }
    const QFileInfo root(file.localRoot);
    const QFileInfo source(file.source);
    const auto canonicalRoot = root.canonicalFilePath();
    if (!root.isDir() || root.isSymLink() || canonicalRoot.isEmpty() || !source.isFile() ||
        source.isSymLink() || !source.canonicalFilePath().startsWith(canonicalRoot + '/')) {
        throw StorageFailure{QCoreApplication::translate(
            "PayloadTransfer",
            "The local bundle file is missing or outside its bundle directory.")};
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
    QBuffer merged(&contents);
    merged.open(QIODevice::ReadOnly);
    writeFile(storage, context, merged, destination, false);
}

} // namespace

void PayloadTransfer::stageFiles(StorageAccess &storage,
                                 StorageJobContext &context,
                                 const StagedPayload &payload)
{
    for (const auto &directory : payload.directories) {
        context.check();
        storage.mkdir(directory);
    }
    for (const auto &file : payload.files) {
        context.check();
        validateFile(file);
        QFile source(file.source);
        if (!source.open(QIODevice::ReadOnly)) {
            throw StorageFailure{QCoreApplication::translate(
                "PayloadTransfer", "A local bundle file could not be opened for transfer.")};
        }
        if (file.appendLines) {
            appendLine(storage, context, source, file.destination);
        } else {
            writeFile(storage, context, source, file.destination, file.allowEmpty);
        }
    }
}
