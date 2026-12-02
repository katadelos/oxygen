#include "mtpstorage.h"

#include "diagnosticlog.h"
#include "kindleusb.h"
#ifdef Q_OS_LINUX
#include "gvfsmtp.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <utility>
#ifdef OXYGEN_HAS_LIBMTP
#include <libmtp.h>
#endif

namespace
{
QString translated(const char *text)
{
    return QCoreApplication::translate("MtpStorage", text);
}

using Failure = StorageFailure;
using Cancelled = StorageCancelled;

#ifdef OXYGEN_HAS_LIBMTP
constexpr qsizetype maxPathLength = 4096;
constexpr qsizetype maxFolderEntries = 10000;
constexpr char unavailableStatus[] = "mtp-unavailable";
constexpr char idleStatus[] = "mtp-idle";

bool safePath(const QString &path)
{
    if (path.isEmpty() || path.size() > maxPathLength || path.contains(QChar::Null) ||
        path.contains('\\') || QDir::isAbsolutePath(path)) {
        return false;
    }
    const auto parts = path.split('/');
    return std::all_of(parts.cbegin(), parts.cend(), [](const QString &part) {
        return !part.isEmpty() && part != "." && part != "..";
    });
}

class MtpSession
{
  public:
    MtpSession(const UsbKindle &device, QVariantMap &fields, StorageJobContext &context)
        : usb(device), record(fields), m_context(context) {}
    virtual ~MtpSession() = default;
    virtual StorageAccess &storage() = 0;
    virtual bool mounted() const { return true; }
    virtual void eject() { requirePresent(); }

    const UsbKindle usb;
    QVariantMap &record;

    void requirePresent() const
    {
        m_context.check();
        const auto present = connectedUsbKindles();
        const auto match =
            std::find_if(present.cbegin(), present.cend(), [&](const UsbKindle &other) {
                return other.id == usb.id && other.connectionId == usb.connectionId &&
                       other.busNumber == usb.busNumber &&
                       other.deviceAddress == usb.deviceAddress;
            });
        if (match == present.cend()) {
            throw Failure{translated("The Kindle disconnected. Reconnect it and retry.")};
        }
    }

  protected:
    StorageJobContext &m_context;

    void setReady(const QString &firmware, StorageCapacity capacity)
    {
        record["firmware"] = firmware;
        record["freeBytes"] = capacity.available;
        record["totalBytes"] = capacity.total;
        record["readOnly"] = !capacity.writable;
        record["writable"] = capacity.writable;
        record["status"] = KindleStorageMetadata::readyStatus;
        record["statusText"] =
            firmware.isEmpty()
                ? translated("MTP storage is connected, but its exact firmware could not be read.")
                : translated("Kindle storage connected over MTP.");
        record["capabilities"] = QVariantMap{{"read", true},
                                             {"write", capacity.writable},
                                             {"browserPreload", false},
                                             {"filesystem", false}};
    }
};

// A direct session owns the libmtp handle on the device worker.
class DirectMtpSession final : public MtpSession, public StorageAccess
{
  public:
    DirectMtpSession(LIBMTP_raw_device_t &raw,
                     const UsbKindle &device,
                     QVariantMap &fields,
                     StorageJobContext &context,
                     quint64 &nextSession)
        : MtpSession(device, fields, context)
    {
        // libmtp's raw-device flags are public, but their symbolic
        // definitions live in its source-only device-flags.h.
        // Do not request kernel-driver detachment or reset-on-close.
        // libmtp may still apply its own protocol-recovery quirks.
        constexpr uint32_t unloadDriver = 0x00000002;
        constexpr uint32_t resetOnClose = 0x10000000;
        raw.device_entry.device_flags &= ~(unloadDriver | resetOnClose);
        m_device.reset(LIBMTP_Open_Raw_Device_Uncached(&raw));
        if (!m_device) {
            throw Failure{
                translated("Close other file-transfer apps and reconnect your Kindle. On Linux, "
                           "disconnect it from the file manager and check USB permissions.")};
        }
        const std::unique_ptr<char, decltype(&free)> serial(LIBMTP_Get_Serialnumber(m_device.get()),
                                                            free);
        // Stock Kindles can leave the MTP serial empty while reporting their
        // serial in the USB descriptor. Recheck the USB instance after opening.
        const auto id = usbKindleIdForSerial(QString::fromUtf8(serial.get()));
        if (!usb.serialPresent || (!id.isEmpty() && id != usb.id)) {
            throw Failure{translated("Oxygen could not confirm the Kindle’s MTP identity. "
                                     "Reconnect it and retry.")};
        }
        requirePresent();
        m_number = ++nextSession;
        initialize();
    }

    StorageAccess &storage() override { return *this; }

    StorageCapacity capacity() override
    {
        m_context.check();
        const auto *space = storageInfo();
        if (space->MaxCapacity > quint64(std::numeric_limits<qint64>::max()) ||
            space->FreeSpaceInBytes > space->MaxCapacity) {
            throw Failure{translated("The Kindle reported invalid storage capacity.")};
        }
        record["freeBytes"] = qint64(space->FreeSpaceInBytes);
        record["totalBytes"] = qint64(space->MaxCapacity);
        return {qint64(space->FreeSpaceInBytes),
                qint64(space->MaxCapacity),
                space->AccessCapability == 0};
    }

    StorageEntry stat(const QString &path) override
    {
        m_context.check();
        if (path.isEmpty() || path == ".") {
            requirePresent();
            return convert(path, Object{0, 0, {}, 0, true});
        }
        return convert(path, find(path));
    }

    QList<StorageEntry> list(const QString &path) override
    {
        m_context.check();
        const auto folder = path.isEmpty() || path == "." ? Object{0, 0, {}, 0, true} : find(path);
        if (!folder.directory) {
            throw Failure{translated("The storage folder is unavailable.")};
        }
        QList<StorageEntry> entries;
        for (const auto &object : list(folder.id)) {
            entries.append(convert(
                path.isEmpty() || path == "." ? object.name : path + '/' + object.name, object));
        }
        return entries;
    }

    QByteArray read(const QString &path, qint64 maximumBytes) override
    {
        if (maximumBytes < 0) {
            throw Failure{translated("The storage read limit is invalid.")};
        }
        m_context.check();
        return read(find(path), maximumBytes);
    }

    void mkdir(const QString &path) override
    {
        m_context.check();
        writable();
        directory(path);
    }

    void write(const QString &path,
               QIODevice &source,
               qint64 size,
               ReplaceMode mode,
               TransferProgress progress) override
    {
        m_context.check();
        if (!safePath(path) || size < 0) {
            throw Failure{translated("The storage write is invalid.")};
        }
        writable();
        const uint32_t parent = directory(QFileInfo(path).path());
        auto previous = child(parent, QFileInfo(path).fileName());
        if (mode == ReplaceMode::CreateOnly && previous.id) {
            throw Failure{translated("The storage file already exists and cannot be overwritten.")};
        }
        if (previous.directory) {
            throw Failure{translated("A folder is blocking a required file on the Kindle.")};
        }
        // MTP has no atomic replacement. Preserve an existing file until its
        // complete replacement can fit, then make the explicit requested overwrite.
        auto *space = storageInfo();
        if (quint64(size) > space->FreeSpaceInBytes) {
            throw Failure{
                translated("There is not enough free space for this file on the Kindle.")};
        }
        if (previous.id) {
            erase(previous);
        }
        requirePresent();
        std::unique_ptr<LIBMTP_file_t, decltype(&LIBMTP_destroy_file_t)> metadata(
            LIBMTP_new_file_t(), LIBMTP_destroy_file_t);
        if (!metadata) {
            throw std::bad_alloc();
        }
        const QByteArray name = QFileInfo(path).fileName().toUtf8();
        metadata->filename = strdup(name.constData());
        metadata->filesize = quint64(size);
        metadata->parent_id = parent;
        metadata->storage_id = m_storageId;
        metadata->filetype = LIBMTP_FILETYPE_UNKNOWN;
        Transfer transfer{m_context};
        transfer.file = &source;
        transfer.size = size;
        transfer.progress = std::move(progress);
        const int result = LIBMTP_Send_File_From_Handler(
            m_device.get(), getBytes, &transfer, metadata.get(), onProgress, &transfer);
        if (result != 0 || transfer.offset != size || m_context.cancelled->load()) {
            // Remove only the newly created object. Never recursively clean a folder.
            if (metadata->item_id) {
                LIBMTP_Delete_Object(m_device.get(), metadata->item_id);
            }
            m_context.check();
            if (transfer.failure) {
                std::rethrow_exception(transfer.failure);
            }
            logErrors("SendObject");
            throw Failure{translated(
                "The file transfer did not finish. Reconnect your Kindle and retry this step.")};
        }
        const auto confirmed = child(parent, QFileInfo(path).fileName());
        if (!confirmed.id || confirmed.directory || confirmed.size != quint64(size)) {
            throw Failure{translated("The Kindle did not confirm the transferred file’s size.")};
        }
    }

    void remove(const StorageEntry &expected) override
    {
        m_context.check();
        if (expected.path.isEmpty() || expected.path == "." || !expected.exists()) {
            throw Failure{translated(
                "The storage entry changed before removal. Its contents were left untouched.")};
        }
        writable();
        const auto object = find(expected.path);
        const auto actual = convert(expected.path, object);
        if (actual.identity != expected.identity || actual.kind != expected.kind ||
            actual.size != expected.size) {
            throw Failure{translated(
                "The storage entry changed before removal. Its contents were left untouched.")};
        }
        if (!object.directory) {
            erase(object);
            return;
        }
        if (!list(object.id).isEmpty()) {
            throw Failure{translated("Only an empty storage folder can be removed.")};
        }
        requirePresent();
        if (LIBMTP_Delete_Object(m_device.get(), object.id) != 0 || find(expected.path).id) {
            logErrors("DeleteEmptyFolder");
            throw Failure{
                translated("The Kindle did not confirm removal of the empty storage folder.")};
        }
    }

  private:
    std::unique_ptr<LIBMTP_mtpdevice_t, decltype(&LIBMTP_Release_Device)> m_device{
        nullptr, LIBMTP_Release_Device};
    quint64 m_number = 0;
    uint32_t m_storageId = 0;

    void initialize()
    {
        if (LIBMTP_Get_Storage(m_device.get(), LIBMTP_STORAGE_SORTBY_NOTSORTED) != 0) {
            throw Failure{translated("The Kindle’s MTP storage could not be read.")};
        }
        int candidates = 0;
        for (auto *item = m_device->storage; item; item = item->next) {
            if (item->MaxCapacity > 0) {
                ++candidates;
                m_storageId = item->id;
            }
        }
        if (candidates != 1 || !m_storageId) {
            throw Failure{translated("Oxygen needs one identifiable Kindle storage area. This MTP "
                                     "device reports none or more than one.")};
        }
        const auto firmware = readFirmware();
        for (const auto path : KindleStorageMetadata::pairingFiles) {
            try {
                const auto marker = find(path);
                if (!marker.id || marker.directory ||
                    marker.size > KindleStorageMetadata::maxPairingBytes) {
                    continue;
                }
                const auto pairing =
                    oxygenPairingSession(read(marker, KindleStorageMetadata::maxPairingBytes));
                if (!pairing.isEmpty()) {
                    record["oxygenSession"] = pairing;
                    break;
                }
            } catch (const Failure &) {
                LIBMTP_Clear_Errorstack(m_device.get());
            }
        }
        record["storageId"] = m_storageId;
        record["sessionId"] = m_number;
        record["storageKey"] = QString("mtp-session:%1:%2").arg(m_number).arg(m_storageId);
        setReady(firmware, capacity());
        DiagnosticLog::instance().record("INFO", "mtp", "Opened Kindle MTP storage session");
    }

    struct Object {
        uint32_t id = 0, parent = 0;
        QString name;
        quint64 size = 0;
        bool directory = false;
    };

    void logErrors(const char *operation) const
    {
        QStringList codes;
        for (auto *error = LIBMTP_Get_Errorstack(m_device.get()); error; error = error->next) {
            codes.append(QString::number(int(error->errornumber)));
        }
        DiagnosticLog::instance().record(
            "ERROR", "mtp.io", QString::fromLatin1(operation) + " · codes=" + codes.join(','));
        LIBMTP_Clear_Errorstack(m_device.get());
    }

    LIBMTP_devicestorage_t *storageInfo()
    {
        requirePresent();
        LIBMTP_Clear_Errorstack(m_device.get());
        if (LIBMTP_Get_Storage(m_device.get(), LIBMTP_STORAGE_SORTBY_NOTSORTED) != 0) {
            logErrors("GetStorage");
            throw Failure{translated(
                "The Kindle’s available MTP storage could not be read. Reconnect it and retry.")};
        }
        for (auto *item = m_device->storage; item; item = item->next) {
            if (item->id == m_storageId) {
                return item;
            }
        }
        throw Failure{translated("The Kindle’s selected MTP storage is no longer available.")};
    }

    void writable()
    {
        auto *item = storageInfo();
        if (item->AccessCapability != 0 || item->MaxCapacity == 0 ||
            item->MaxCapacity > quint64(std::numeric_limits<qint64>::max()) ||
            item->FreeSpaceInBytes > item->MaxCapacity) {
            throw Failure{translated("The Kindle did not report writable storage with reliable "
                                     "free-space information.")};
        }
    }

    QList<Object> list(uint32_t parent)
    {
        requirePresent();
        LIBMTP_Clear_Errorstack(m_device.get());
        auto *files = LIBMTP_Get_Files_And_Folders(
            m_device.get(), m_storageId, parent ? parent : LIBMTP_FILES_AND_FOLDERS_ROOT);
        QList<Object> result;
        bool invalid = false;
        while (files) {
            auto *next = files->next;
            if (result.size() >= maxFolderEntries || !files->filename ||
                files->storage_id != m_storageId) {
                invalid = true;
            } else {
                const Object object{files->item_id,
                                    files->parent_id,
                                    QString::fromUtf8(files->filename),
                                    files->filesize,
                                    files->filetype == LIBMTP_FILETYPE_FOLDER};
                if (!object.id || !safePath(object.name) || object.name.contains('/')) {
                    invalid = true;
                } else {
                    result.append(object);
                }
            }
            files->next = nullptr;
            LIBMTP_destroy_file_t(files);
            files = next;
        }
        if (LIBMTP_Get_Errorstack(m_device.get())) {
            logErrors("ListObjects");
            throw Failure{translated(
                "Oxygen could not read a folder on the Kindle over MTP. Reconnect it and retry.")};
        }
        if (invalid) {
            throw Failure{translated("The Kindle returned an unsupported MTP folder listing.")};
        }
        m_context.check();
        return result;
    }

    Object child(uint32_t parent, const QString &name)
    {
        Object match;
        for (const auto &object : list(parent)) {
            if (object.name == name) {
                if (match.id) {
                    throw Failure{translated("The Kindle contains duplicate file names. Oxygen "
                                             "cannot safely choose between them.")};
                }
                match = object;
            }
        }
        return match;
    }

    Object find(const QString &path)
    {
        if (!safePath(path)) {
            throw Failure{translated("The storage path is unsafe.")};
        }
        Object object;
        const auto parts = path.split('/');
        for (qsizetype i = 0; i < parts.size(); ++i) {
            object = child(object.id, parts[i]);
            if (!object.id) {
                return {};
            }
            if (i + 1 < parts.size() && !object.directory) {
                throw Failure{translated("A file is blocking a required folder on the Kindle.")};
            }
        }
        return object;
    }

    uint32_t directory(const QString &path)
    {
        if (path.isEmpty() || path == ".") {
            return 0;
        }
        if (!safePath(path)) {
            throw Failure{translated("The storage folder path is unsafe.")};
        }
        uint32_t parent = 0;
        for (const auto &part : path.split('/')) {
            auto object = child(parent, part);
            if (!object.id) {
                requirePresent();
                QByteArray name = part.toUtf8();
                const auto id =
                    LIBMTP_Create_Folder(m_device.get(), name.data(), parent, m_storageId);
                if (!id) {
                    logErrors("CreateFolder");
                    throw Failure{
                        translated("Oxygen could not create a required folder on the Kindle.")};
                }
                object = child(parent, part);
                if (object.id != id || !object.directory) {
                    throw Failure{translated("The Kindle did not confirm the new folder.")};
                }
            }
            if (!object.directory) {
                throw Failure{translated("A file is blocking a required folder on the Kindle.")};
            }
            parent = object.id;
        }
        return parent;
    }

    struct Transfer {
        const StorageJobContext &context;

        explicit Transfer(const StorageJobContext &context) : context(context) {}

        QIODevice *file = nullptr;
        QByteArray bytes;
        qint64 offset = 0, size = 0, limit = 0;
        StorageAccess::TransferProgress progress;
        std::exception_ptr failure;
    };

    static int onProgress(uint64_t sent, uint64_t, const void *data)
    {
        auto *transfer = static_cast<Transfer *>(const_cast<void *>(data));
        try {
            transfer->context.check();
            if (transfer->progress) {
                transfer->progress(qint64(sent));
            }
            return 0;
        } catch (...) {
            transfer->failure = std::current_exception();
            return 1;
        }
    }

    static uint16_t
    putBytes(void *, void *data, uint32_t length, unsigned char *bytes, uint32_t *accepted)
    {
        auto *transfer = static_cast<Transfer *>(data);
        *accepted = 0;
        if (transfer->context.cancelled->load()) {
            return LIBMTP_HANDLER_RETURN_CANCEL;
        }
        if (qint64(length) > transfer->limit - transfer->bytes.size()) {
            return LIBMTP_HANDLER_RETURN_ERROR;
        }
        try {
            transfer->bytes.append(reinterpret_cast<const char *>(bytes), length);
            *accepted = length;
            return LIBMTP_HANDLER_RETURN_OK;
        } catch (...) {
            transfer->failure = std::current_exception();
            return LIBMTP_HANDLER_RETURN_ERROR;
        }
    }

    static uint16_t
    getBytes(void *, void *data, uint32_t requested, unsigned char *bytes, uint32_t *provided)
    {
        auto *transfer = static_cast<Transfer *>(data);
        *provided = 0;
        if (transfer->context.cancelled->load()) {
            return LIBMTP_HANDLER_RETURN_CANCEL;
        }
        try {
            const qint64 length = qMin(qint64(requested), transfer->size - transfer->offset);
            if (length < 0) {
                return LIBMTP_HANDLER_RETURN_ERROR;
            }
            if (transfer->file->read(reinterpret_cast<char *>(bytes), length) != length) {
                return LIBMTP_HANDLER_RETURN_ERROR;
            }
            transfer->offset += length;
            *provided = uint32_t(length);
            return LIBMTP_HANDLER_RETURN_OK;
        } catch (...) {
            transfer->failure = std::current_exception();
            return LIBMTP_HANDLER_RETURN_ERROR;
        }
    }

    QByteArray read(const Object &object, qint64 limit)
    {
        if (!object.id || object.directory || object.size > quint64(limit)) {
            throw Failure{
                translated("A required Kindle file is missing or too large to check safely.")};
        }
        requirePresent();
        Transfer transfer{m_context};
        transfer.limit = limit;
        const int result = LIBMTP_Get_File_To_Handler(
            m_device.get(), object.id, putBytes, &transfer, nullptr, nullptr);
        m_context.check();
        if (transfer.failure) {
            std::rethrow_exception(transfer.failure);
        }
        if (result != 0 || quint64(transfer.bytes.size()) != object.size) {
            logErrors("ReadObject");
            throw Failure{translated("Oxygen could not read a required file from the Kindle.")};
        }
        return transfer.bytes;
    }

    void erase(const Object &object)
    {
        requirePresent();
        if (!object.id || object.directory) {
            throw Failure{
                translated("Only the expected regular files can be removed from the Kindle.")};
        }
        if (LIBMTP_Delete_Object(m_device.get(), object.id) != 0) {
            logErrors("DeleteObject");
            throw Failure{translated(
                "Oxygen could not remove a file from the Kindle. Reconnect it and retry.")};
        }
        if (child(object.parent, object.name).id) {
            throw Failure{translated("The Kindle did not confirm that the file was removed.")};
        }
    }

    QString readFirmware()
    {
        QString firmware;
        try {
            const auto version = find(QLatin1StringView(KindleStorageMetadata::versionFile));
            if (version.id && !version.directory &&
                version.size <= KindleStorageMetadata::maxVersionBytes) {
                const auto text =
                    QString::fromUtf8(read(version, KindleStorageMetadata::maxVersionBytes))
                        .trimmed();
                static const QRegularExpression pattern(
                    "\\AKindle[ \\t]+([0-9]{1,2}(?:\\.[0-9]{1,2}){1,5})(?:[ "
                    "\\t]+\\([^\\r\\n()]*\\))?\\z");
                const auto match = pattern.match(text);
                if (match.hasMatch()) {
                    firmware = match.captured(1);
                }
            }
        } catch (const Failure &) {
            // Some devices filter system objects. An exact dotted DeviceVersion
            // is still evidence; build identifiers and missing values are not.
            LIBMTP_Clear_Errorstack(m_device.get());
        }
        if (firmware.isEmpty()) {
            char *versionText = LIBMTP_Get_Deviceversion(m_device.get());
            const QString text = versionText ? QString::fromUtf8(versionText).trimmed() : QString();
            free(versionText);
            static const QRegularExpression pattern(R"(\A5(?:\.[0-9]{1,2}){1,5}\z)");
            if (pattern.match(text).hasMatch()) {
                firmware = text;
            }
        }
        return firmware;
    }

    StorageEntry convert(const QString &path, const Object &object) const
    {
        if (!object.id && !object.directory) {
            return {path, StorageEntry::Kind::Missing, 0, {}, 0};
        }
        if (object.size > quint64(std::numeric_limits<qint64>::max())) {
            throw Failure{translated("The Kindle reported an invalid file size.")};
        }
        m_context.check();
        const auto identity = QByteArray::number(m_number) + ':' + QByteArray::number(m_storageId) +
                              ':' + QByteArray::number(object.id);
        return {path,
                object.directory ? StorageEntry::Kind::Directory : StorageEntry::Kind::File,
                qint64(object.size),
                identity,
                0};
    }
};

#ifdef Q_OS_LINUX
// GNOME owns the USB handle while its MTP mount is active.
class DesktopMtpSession final : public MtpSession
{
  public:
    DesktopMtpSession(GvfsMtpMount mount, QVariantMap &fields, StorageJobContext &context,
                      quint64 number)
        : MtpSession(mount.usb, fields, context), m_mount(std::move(mount)),
          m_storage(m_mount, context)
    {
        record["sessionId"] = number;
        record["storageKey"] = QString("gvfs-mtp:%1").arg(number);
        record["oxygenSession"] = m_mount.pairingSession;
        setReady(m_mount.firmware, m_mount.capacity);
        DiagnosticLog::instance().record("INFO", "mtp", "Opened desktop MTP mount");
    }

    StorageAccess &storage() override { return m_storage; }
    bool mounted() const override { return m_mount.isCurrent(); }
    void eject() override { m_mount.unmount(); }

  private:
    GvfsMtpMount m_mount;
    GvfsMtpAccess m_storage;
};
#endif
#endif

// Called only on the shared device executor. Discovery and device jobs cannot
// interleave libmtp calls or change the selected session during a transfer.
class MtpDevice : public QObject
{
  public:
    QVariantMap discover(bool enabled,
                         const QString &selected,
                         const QList<UsbKindle> &inventory,
                         bool retryFailed,
                         const std::shared_ptr<std::atomic_bool> &cancelled)
    {
        m_context = {cancelled, {}};
#ifdef OXYGEN_HAS_LIBMTP
        if (!enabled) {
            m_session.reset();
            m_connections.clear();
            return {};
        }
        if (!m_initialized) {
            LIBMTP_Init();
            LIBMTP_Set_Debug(LIBMTP_DEBUG_NONE);
            m_initialized = true;
        }
        try {
            scan(inventory, selected, retryFailed);
        } catch (const Cancelled &) {
            return {};
        } catch (const Failure &error) {
            DiagnosticLog::instance().record("ERROR", "mtp", error.message);
        }
        QVariantMap result;
        for (auto it = m_connections.cbegin(); it != m_connections.cend(); ++it) {
            if (!it->record.isEmpty()) {
                result.insert(it.key(), it->record);
            }
        }
        return result;
#else
        Q_UNUSED(enabled)
        Q_UNUSED(selected)
        Q_UNUSED(inventory)
        Q_UNUSED(retryFailed)
        return {};
#endif
    }

    void execute(const StorageBinding &binding, const StorageWork &work, StorageJobContext context)
    {
        m_context = std::move(context);
#ifdef OXYGEN_HAS_LIBMTP
        auto &session = selected(binding);
        try {
            session.requirePresent();
            if (!session.mounted()) {
                throw Failure{translated(
                    "The selected MTP storage session changed. Refresh the device and retry.")};
            }
            work(session.storage(), m_context);
            m_context.check();
        } catch (...) {
            m_session.reset();
            auto &connection = m_connections[binding.deviceId];
            connection.record.clear();
            connection.probed = false;
            throw;
        }
#else
        Q_UNUSED(binding)
        Q_UNUSED(work)
        throw Failure{translated("MTP storage is not available on this platform.")};
#endif
    }

    void release(const StorageBinding &binding, StorageJobContext context)
    {
        m_context = std::move(context);
#ifdef OXYGEN_HAS_LIBMTP
        m_context.check();
        selected(binding).eject();
        releaseConnection(binding.deviceId);
#else
        Q_UNUSED(binding)
        throw Failure{translated("MTP storage is not available on this platform.")};
#endif
    }

  private:
    StorageJobContext m_context;
    QString m_selected;

#ifdef OXYGEN_HAS_LIBMTP
    bool m_initialized = false;
    quint64 m_nextSession = 0;

    struct Connection {
        QString instance;
        QVariantMap record;
        bool released = false;
        bool probed = false;
    };

    // A session refers to its connection record. Map entries stay in place across scans.
    QMap<QString, Connection> m_connections;
    std::unique_ptr<MtpSession> m_session;

    MtpSession &selected(const StorageBinding &binding)
    {
        if (!m_session || m_session->usb.id != binding.deviceId || binding.storageKey.isEmpty() ||
            m_session->record.value("storageKey").toString() != binding.storageKey) {
            throw Failure{translated(
                "The selected MTP storage session changed. Refresh the device and retry.")};
        }
        return *m_session;
    }

    static QVariantMap unavailableRecord(const UsbKindle &usb)
    {
        return {{"id", usb.id},
                {"transport", MtpStorage::transportName},
                {"connectionId", usb.connectionId},
                {"name", "Kindle"},
                {"path", ""},
                {"modelId", usb.modelId},
                {"modelCode", usb.modelCode},
                {"firmware", ""},
                {"status", unavailableStatus},
                {"readOnly", true},
                {"writable", false},
                {"freeBytes", qint64(-1)},
                { "totalBytes",
                  qint64(-1) }};
    }

#ifdef Q_OS_LINUX
    bool useDesktopMount(const UsbKindle &usb, Connection &connection)
    {
        try {
            auto mount = mountedGvfsMtp(usb);
            if (!mount)
                return false;
            auto &record = connection.record;
            record = unavailableRecord(usb);
            if (usb.id == m_selected) {
                m_session = std::make_unique<DesktopMtpSession>(
                    std::move(*mount), record, m_context, ++m_nextSession);
            } else {
                record["status"] = idleStatus;
            }
        } catch (const Failure &error) {
            if (connection.record.value("mountError") != error.message)
                DiagnosticLog::instance().record("ERROR", "mtp.connection", error.message);
            connection.record = unavailableRecord(usb);
            connection.record["statusText"] = error.message;
            connection.record["mountError"] = error.message;
        }
        connection.probed = true;
        return true;
    }
#endif

    void discoverRecord(LIBMTP_raw_device_t &raw, const UsbKindle &usb)
    {
        auto &connection = m_connections[usb.id];
        if (connection.released || (m_session && m_session->usb.id == usb.id)) {
            return;
        }
        const auto previousError = connection.record.value("statusText");
        auto &record = connection.record;
        record = unavailableRecord(usb);
        if (usb.id == m_selected) {
            try {
                m_session =
                    std::make_unique<DirectMtpSession>(raw, usb, record, m_context, m_nextSession);
            } catch (const Failure &error) {
                record["statusText"] = error.message;
                record["mountError"] = error.message;
            }
        } else {
            record["status"] = idleStatus;
        }
        if (record.value("status") == unavailableStatus &&
            record.value("statusText") != previousError) {
            DiagnosticLog::instance().record(
                "ERROR", "mtp.connection", record.value("statusText").toString());
        }
    }

    void updateConnections(const QList<UsbKindle> &usbDevices)
    {
        QSet<QString> present;
        for (const auto &usb : usbDevices) {
            present.insert(usb.id);
            auto &connection = m_connections[usb.id];
            if (connection.instance != usb.connectionId) {
                connection = {usb.connectionId, {}};
            }
        }
        m_connections.removeIf(
            [&](QMap<QString, Connection>::iterator it) { return !present.contains(it.key()); });
        if (!m_session) {
            return;
        }
        const auto &usb = m_session->usb;
        auto connection = m_connections.find(usb.id);
        if (connection == m_connections.end() || connection->instance != usb.connectionId) {
            m_session.reset();
        } else if (!m_session->mounted()) {
            connection->record.clear();
            connection->probed = false;
            m_session.reset();
        } else if (usb.id != m_selected) {
            connection->record["status"] = idleStatus;
            connection->record["writable"] = false;
            connection->record.remove("storageKey");
            m_session.reset();
        }
    }

    void scan(const QList<UsbKindle> &usbDevices, const QString &selected, bool retryFailed)
    {
        m_context.check();
        const bool selectionChanged = m_selected != selected;
        m_selected = selected;
        updateConnections(usbDevices);
        QList<UsbKindle> pending;
        for (const auto &usb : usbDevices) {
            auto &connection = m_connections[usb.id];
            if (connection.released || (m_session && m_session->usb.id == usb.id) ||
                !usb.busNumber || !usb.deviceAddress) {
                continue;
            }
            if (retryFailed || (selectionChanged && usb.id == selected)) {
                connection.probed = false;
            }
#ifdef Q_OS_LINUX
            // A desktop automount may finish just after an initial USB claim fails.
            if ((!connection.probed ||
                 (usb.id == selected && (connection.record.isEmpty() ||
                                         connection.record.value("status") == unavailableStatus))) &&
                useDesktopMount(usb, connection))
                continue;
#endif
            if (!connection.probed) {
                pending.append(usb);
            }
        }
        if (pending.isEmpty()) {
            return;
        }
        LIBMTP_raw_device_t *raw = nullptr;
        int count = 0;
        const auto detected = LIBMTP_Detect_Raw_Devices(&raw, &count);
        const std::unique_ptr<LIBMTP_raw_device_t, decltype(&free)> rawOwner(raw, free);
        const auto enumerationError = translated("Oxygen could not enumerate MTP devices. Check USB "
                                                 "permissions and close other file-transfer apps.");
        if (detected != LIBMTP_ERROR_NONE && detected != LIBMTP_ERROR_NO_DEVICE_ATTACHED) {
            DiagnosticLog::instance().record("ERROR", "mtp", enumerationError);
            count = 0;
        }
        for (const auto &usb : std::as_const(pending)) {
            m_context.check();
            auto &connection = m_connections[usb.id];
            bool found = false;
            for (int i = 0; i < count; ++i) {
                if (raw[i].device_entry.vendor_id == UsbKindle::amazonVendorId &&
                    usb.busNumber == raw[i].bus_location && usb.deviceAddress == raw[i].devnum) {
                    discoverRecord(raw[i], usb);
                    found = true;
                    break;
                }
            }
            if (!found && !connection.record.isEmpty()) {
                connection.record = unavailableRecord(usb);
                connection.record["statusText"] = enumerationError;
                connection.record["mountError"] = enumerationError;
            }
            connection.probed = true;
        }
    }

    void releaseConnection(const QString &id)
    {
        m_session.reset();
        auto &connection = m_connections[id];
        connection.released = true;
        connection.record["status"] = "mtp-released";
        connection.record["writable"] = false;
        connection.record["statusText"] =
            translated("Oxygen has released this Kindle’s MTP connection.");
    }

#endif
};
} // namespace

struct MtpStorage::Private {
    QThread thread;
    MtpDevice *device = new MtpDevice;
    bool enabled = false, paused = false, refreshPending = false, retryPending = false;
    std::shared_ptr<std::atomic_bool> cancelled;
    QString selected;
    QList<UsbKindle> inventory;
    QVariantMap devices;

    Private()
    {
        device->moveToThread(&thread);
        QObject::connect(&thread, &QThread::finished, device, &QObject::deleteLater);
        thread.setObjectName("oxygen-device");
        thread.start();
    }
};

MtpStorage::MtpStorage(bool enabled, QObject *parent)
    : QObject(parent), m_private(std::make_unique<Private>())
{
    setEnabled(enabled);
}

MtpStorage::~MtpStorage()
{
    cancel();
    m_private->thread.quit();
    m_private->thread.wait();
}

QObject *MtpStorage::executor() const
{
    return m_private->device;
}

QVariantMap MtpStorage::status(const QString &id, const QString &connection) const
{
    const auto record = m_private->devices.value(id).toMap();
    return record.value("connectionId") == connection ? record : QVariantMap{};
}

void MtpStorage::setEnabled(bool enabled)
{
    if (m_private->enabled == enabled) {
        return;
    }
    cancel();
    m_private->enabled = enabled;
    if (!enabled) {
        m_private->devices.clear();
        m_private->selected.clear();
        emit changed();
    }
    refresh();
}

void MtpStorage::setInventory(const QList<UsbKindle> &devices)
{
    m_private->inventory = devices;
    refresh();
}

void MtpStorage::refresh(bool retryFailed)
{
    auto *d = m_private.get();
    d->retryPending |= retryFailed;
    if (d->cancelled || d->paused) {
        d->refreshPending = true;
        return;
    }
    d->refreshPending = false;
    d->cancelled = std::make_shared<std::atomic_bool>(false);
    QMetaObject::invokeMethod(executor(),
                              [this,
                               d,
                               enabled = d->enabled,
                               selected = d->selected,
                               inventory = d->inventory,
                               retry = std::exchange(d->retryPending, false),
                               cancelled = d->cancelled] {
                                  const auto devices = d->device->discover(
                                      enabled, selected, inventory, retry, cancelled);
                                  QMetaObject::invokeMethod(this, [this, d, devices, cancelled] {
                                      d->cancelled.reset();
                                      if (!cancelled->load() && d->devices != devices) {
                                          d->devices = devices;
                                          emit changed();
                                      }
                                      if (d->refreshPending) {
                                          refresh();
                                      }
                                  });
                              });
}

void MtpStorage::pauseDiscovery(bool paused)
{
    m_private->paused = paused;
    if (!paused && m_private->refreshPending) {
        refresh();
    }
}

void MtpStorage::cancel()
{
    if (m_private->cancelled) {
        m_private->cancelled->store(true);
    }
}

void MtpStorage::setDevice(const QString &deviceId)
{
    if (m_private->selected == deviceId) {
        return;
    }
    cancel();
    m_private->selected = deviceId;
    refresh();
}

void MtpStorage::execute(const StorageBinding &binding,
                         const StorageWork &work,
                         StorageJobContext context)
{
    Q_ASSERT(QThread::currentThread() == executor()->thread());
    m_private->device->execute(binding, work, std::move(context));
}

void MtpStorage::release(const StorageBinding &binding, StorageJobContext context)
{
    Q_ASSERT(QThread::currentThread() == executor()->thread());
    m_private->device->release(binding, std::move(context));
    QMetaObject::invokeMethod(this, [this] { refresh(); });
}
