#include "browserstate.h"

#include "diagnosticlog.h"
#include "filesystemaccess.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QtEndian>

#include <memory>
#include <sqlite3.h>

namespace
{
constexpr QLatin1StringView
    databaseRelative(".active_content_sandbox/browser/resource/LocalStorage/file__0.localstorage");

QString translated(const char *text)
{
    return QCoreApplication::translate("BrowserStatePreparer", text);
}

void check(int code, StorageJobContext &context)
{
    context.check();
    if (code == SQLITE_OK || code == SQLITE_ROW || code == SQLITE_DONE) {
        return;
    }
    DiagnosticLog::instance().record("ERROR", "browser", QString::fromUtf8(sqlite3_errstr(code)));
    if (code == SQLITE_BUSY || code == SQLITE_LOCKED) {
        throw StorageFailure{translated(
            "The browser database is in use. Close tools accessing the Kindle and retry.")};
    }
    throw StorageFailure{translated(
        "The browser’s startup page could not be updated. Reconnect your Kindle and retry.")};
}

using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement statement(sqlite3 *database, const char *sql, StorageJobContext &context)
{
    sqlite3_stmt *raw = nullptr;
    const int code = sqlite3_prepare_v2(database, sql, -1, &raw, nullptr);
    Statement result(raw, sqlite3_finalize);
    check(code, context);
    return result;
}

void validateUrl(const QString &address)
{
    if (address == "file:///mnt/us/kindlebreak.html" || address == "file:///mnt/us/prime.html") {
        return;
    }
    const QUrl url(address, QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https") ||
        url.host().isEmpty() || !url.userInfo().isEmpty()) {
        throw StorageFailure{translated("The browser startup address is invalid.")};
    }
}

struct StoredValue {
    bool exists = false;
    int type = SQLITE_TEXT;
    QByteArray json;
};

StoredValue storedValue(sqlite3 *database, const char *key, StorageJobContext &context)
{
    auto query = statement(database, "SELECT value FROM ItemTable WHERE key=?1", context);
    check(sqlite3_bind_text(query.get(), 1, key, -1, SQLITE_STATIC), context);
    const int result = sqlite3_step(query.get());
    check(result, context);
    if (result == SQLITE_DONE) {
        auto encoding = statement(database, "PRAGMA encoding", context);
        check(sqlite3_step(encoding.get()), context);
        const auto name = reinterpret_cast<const char *>(sqlite3_column_text(encoding.get(), 0));
        return {false,
                QByteArray(name).compare("UTF-16le", Qt::CaseInsensitive) == 0 ? SQLITE_TEXT
                                                                               : SQLITE_BLOB,
                {}};
    }
    StoredValue value{true, sqlite3_column_type(query.get(), 0), {}};
    if (value.type == SQLITE_TEXT) {
        value.json = QByteArray(reinterpret_cast<const char *>(sqlite3_column_text(query.get(), 0)),
                                sqlite3_column_bytes(query.get(), 0));
    } else if (value.type == SQLITE_BLOB) {
        const auto *bytes = static_cast<const char *>(sqlite3_column_blob(query.get(), 0));
        const int length = sqlite3_column_bytes(query.get(), 0);
        if (length % 2 != 0) {
            throw StorageFailure{
                translated("The browser’s saved startup page has an unsupported format.")};
        }
        QString decoded(length / 2, QChar());
        for (int i = 0; i < length / 2; ++i) {
            decoded[i] = QChar(qFromLittleEndian<quint16>(bytes + i * 2));
        }
        if (!decoded.isValidUtf16()) {
            throw StorageFailure{
                translated("The browser’s saved startup page has an unsupported format.")};
        }
        value.json = decoded.toUtf8();
    } else {
        throw StorageFailure{
            translated("The browser’s saved startup page has an unsupported format.")};
    }
    return value;
}

void writeValue(sqlite3 *database,
                const char *key,
                const QByteArray &json,
                const StoredValue &previous,
                StorageJobContext &context)
{
    auto update = statement(database,
                            previous.exists ? "UPDATE ItemTable SET value=?1 WHERE key=?2"
                                            : "INSERT INTO ItemTable(value,key) VALUES(?1,?2)",
                            context);
    if (previous.type == SQLITE_BLOB) {
        // Kindle WebKit stores its String values as UTF-16LE UChar bytes.
        const auto text = QString::fromUtf8(json);
        QByteArray bytes(text.size() * 2, '\0');
        for (qsizetype i = 0; i < text.size(); ++i) {
            qToLittleEndian<quint16>(text[i].unicode(), bytes.data() + i * 2);
        }
        check(sqlite3_bind_blob(update.get(), 1, bytes.constData(), bytes.size(), SQLITE_TRANSIENT),
              context);
    } else {
        check(sqlite3_bind_text(update.get(), 1, json.constData(), json.size(), SQLITE_TRANSIENT),
              context);
    }
    check(sqlite3_bind_text(update.get(), 2, key, -1, SQLITE_STATIC), context);
    check(sqlite3_step(update.get()), context);
    if (sqlite3_changes(database) != 1) {
        throw StorageFailure{
            translated("The browser’s saved startup page has an unsupported format.")};
    }
}

void updateBrowser(sqlite3 *database, const QString &url, StorageJobContext &context)
{
    const auto previousSettings = storedValue(database, "settings", context);
    QJsonObject settings;
    if (previousSettings.exists) {
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(previousSettings.json, &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            throw StorageFailure{
                translated("The browser’s saved startup page has an unsupported format.")};
        }
        settings = document.object();
    }
    settings["javascriptDisabled"] = false;
    settings["imagesDisabled"] = false;
    writeValue(database,
               "settings",
               QJsonDocument(settings).toJson(QJsonDocument::Compact),
               previousSettings,
               context);

    const auto wrapped = QJsonDocument(QJsonArray{url}).toJson(QJsonDocument::Compact);
    writeValue(database,
               "lastUrl",
               wrapped.mid(1, wrapped.size() - 2),
               storedValue(database, "lastUrl", context),
               context);
}
} // namespace

void BrowserState::prepare(const StorageBinding &binding,
                           const QString &url,
                           bool clearLog,
                           StorageJobContext &context)
{
    context.check();
    validateUrl(url);
    FilesystemAccess storage(binding, context);
    const auto existing = storage.stat(databaseRelative);
    if (existing.exists() && !existing.file()) {
        throw StorageFailure{
            translated("A browser file has an unexpected type. Oxygen left it untouched.")};
    }
    storage.mkdir(QFileInfo(QString(databaseRelative)).path());
    // SQLite owns its journal/WAL. Only verify those paths stay on this storage.
    for (const auto suffix : {"-journal", "-wal", "-shm"}) {
        const auto sidecar = storage.stat(databaseRelative + suffix);
        if (sidecar.exists() && !sidecar.file()) {
            throw StorageFailure{
                translated("A browser file has an unexpected type. Oxygen left it untouched.")};
        }
    }
    storage.capacity();
    sqlite3 *raw = nullptr;
    const auto path = QDir(binding.root).filePath(databaseRelative).toUtf8();
    const int code =
        sqlite3_open_v2(path.constData(),
                        &raw,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOFOLLOW,
                        nullptr);
    Database database(raw, sqlite3_close);
    check(code, context);
    sqlite3_progress_handler(
        raw,
        1000,
        [](void *data) {
            const auto *cancelled = static_cast<std::atomic_bool *>(data);
            return cancelled && cancelled->load(std::memory_order_relaxed) ? 1 : 0;
        },
        context.cancelled.get());
    if (!existing.exists()) {
        check(sqlite3_exec(raw, "PRAGMA encoding='UTF-16le'", nullptr, nullptr, nullptr), context);
    }
    check(sqlite3_exec(raw, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr), context);
    check(
        sqlite3_exec(raw,
                     "CREATE TABLE IF NOT EXISTS ItemTable "
                     "(key TEXT UNIQUE ON CONFLICT REPLACE, value TEXT NOT NULL ON CONFLICT FAIL)",
                     nullptr,
                     nullptr,
                     nullptr),
        context);
    updateBrowser(raw, url, context);
    storage.capacity();
    check(sqlite3_exec(raw, "COMMIT", nullptr, nullptr, nullptr), context);
    // Closing an uncommitted connection rolls back any failed/cancelled update.
    database.reset();
    if (clearLog) {
        const auto log = storage.stat(QStringLiteral("kindlebreak_log.txt"));
        if (log.exists() && !log.file()) {
            throw StorageFailure{
                translated("A browser file has an unexpected type. Oxygen left it untouched.")};
        }
        if (log.file()) {
            storage.remove(log);
        }
    }
}
