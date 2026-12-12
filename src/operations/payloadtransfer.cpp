#include "payloadtransfer.h"

#include "gold/goldfiles.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

namespace
{
constexpr qint64 protectedLimit = 64LL * 1024;

QString translated(const char *message)
{
    return QCoreApplication::translate("PayloadTransfer", message);
}

[[noreturn]] void fail(const char *message)
{
    throw StorageFailure{translated(message)};
}

void requirePath(const QString &path)
{
    if (!GoldFiles::relativePath(path)) {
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

void writeFile(StorageAccess &storage,
               StorageJobContext &context,
               QFile &source,
               const QString &destination,
               bool allowEmpty)
{
    context.check();
    requirePath(destination);
    if (!source.seek(0) || (source.size() == 0 && !allowEmpty)) {
        fail("The prepared file is empty or unreadable.");
    }
    const auto parent = QFileInfo(destination).path();
    if (parent != ".") {
        storage.mkdir(parent);
    }
    storage.write(
        destination,
        source,
        source.size(),
        StorageAccess::ReplaceMode::ReplaceFile,
        [&](qint64 completed) {
            report(context, completed, source.size(), translated("Copying %1…").arg(destination));
        });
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
        validateLocal(file);
        QFile source(file.source);
        if (!source.open(QIODevice::ReadOnly)) {
            fail("A local bundle file could not be opened for transfer.");
        }
        if (file.appendLines) {
            appendLine(storage, context, source, file.destination);
        } else {
            writeFile(storage, context, source, file.destination, file.allowEmpty);
        }
    }
}
