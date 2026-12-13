#include "mtpstorage.h"

#include "diagnosticlog.h"
#include "kindleusb.h"
#include "storagepath.h"
#ifdef Q_OS_LINUX
#include "gvfsmtp.h"
#endif

#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <utility>
#ifdef OXYGEN_HAS_LIBMTP
#include <libmtp.h>
#endif

QString MtpStatus::code() const
{
    switch (state) {
    case Idle:
        return "mtp-idle";
    case Ready:
        return KindleStorageMetadata::readyStatus;
    case Unavailable:
        return "mtp-unavailable";
    case Released:
        return "mtp-released";
    case NoMtp:
    case Unprobed:
        return {};
    }
    Q_UNREACHABLE();
}

bool MtpStatus::operator==(const MtpStatus &other) const
{
    return state == other.state && connection == other.connection && firmware == other.firmware &&
           session == other.session && storageKey == other.storageKey && message == other.message &&
           details == other.details;
}

namespace
{
using MtpRecords = QHash<QString, MtpStatus>;
using Failure = StorageFailure;
using Cancelled = StorageCancelled;

#ifdef OXYGEN_HAS_LIBMTP
constexpr qsizetype maxPathLength = 4096;
constexpr qsizetype maxFolderEntries = 10000;

bool safePath(const QString &path)
{
    return path.size() <= maxPathLength && StoragePath::isRelative(path);
}

class MtpSession
{
  public:
    MtpSession(const UsbKindle &device, MtpStatus &fields, StorageJobContext &context)
        : usb(device), record(fields), m_context(context)
    {
    }

    virtual ~MtpSession() = default;
    virtual StorageAccess &storage() = 0;

    virtual bool mounted() const { return true; }

    virtual void eject() { requirePresent(); }

    const UsbKindle usb;
    MtpStatus &record;

    void requirePresent() const
    {
        m_context.check();
        const auto present = connectedUsbKindles();
        const auto match =
            std::find_if(present.cbegin(), present.cend(), [&](const UsbKindle &other) {
                return other.id == usb.id && other.connectionId == usb.connectionId &&
                       other.busNumber == usb.busNumber && other.deviceAddress == usb.deviceAddress;
            });
        if (match == present.cend()) {
            throw Failure{MtpStorage::tr("The Kindle disconnected. Reconnect it and retry.")};
        }
    }

  protected:
    StorageJobContext &m_context;

    void setReady(const QString &firmware, StorageCapacity capacity)
    {
        record.state = MtpStatus::Ready;
        record.firmware = firmware;
        record.details.capacity = capacity;
        record.message =
            firmware.isEmpty()
                ? MtpStorage::tr(
                      "MTP storage is connected, but its exact firmware could not be read.")
                : MtpStorage::tr("Kindle storage connected over MTP.");
    }
};

// A direct session owns the libmtp handle on the device worker.
class DirectMtpSession final : public MtpSession, public StorageAccess
{
  public:
    DirectMtpSession(LIBMTP_raw_device_t &raw,
                     const UsbKindle &device,
                     MtpStatus &fields,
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
            throw Failure{MtpStorage::tr(
                "Close other file-transfer apps and reconnect your Kindle. On Linux, "
                "disconnect it from the file manager and check USB permissions.")};
        }
        const std::unique_ptr<char, decltype(&free)> serial(LIBMTP_Get_Serialnumber(m_device.get()),
                                                            free);
        // Stock Kindles can leave the MTP serial empty while reporting their
        // serial in the USB descriptor. Recheck the USB instance after opening.
        const auto id = usbKindleIdForSerial(QString::fromUtf8(serial.get()));
        if (!usb.serialPresent || (!id.isEmpty() && id != usb.id)) {
            throw Failure{MtpStorage::tr("Oxygen could not confirm the Kindle’s MTP identity. "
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
            throw Failure{MtpStorage::tr("The Kindle reported invalid storage capacity.")};
        }
        record.details.capacity = {qint64(space->FreeSpaceInBytes),
                                   qint64(space->MaxCapacity),
                                   space->AccessCapability == 0};
        return record.details.capacity;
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
            throw Failure{MtpStorage::tr("The storage folder is unavailable.")};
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
            throw Failure{MtpStorage::tr("The storage read limit is invalid.")};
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
            throw Failure{MtpStorage::tr("The storage write is invalid.")};
        }
        writable();
        const uint32_t parent = directory(QFileInfo(path).path());
        auto previous = child(parent, QFileInfo(path).fileName());
        if (mode == ReplaceMode::CreateOnly && previous.id) {
            throw Failure{
                MtpStorage::tr("The storage file already exists and cannot be overwritten.")};
        }
        if (previous.directory) {
            throw Failure{MtpStorage::tr("A folder is blocking a required file on the Kindle.")};
        }
        // MTP has no atomic replacement. Preserve an existing file until its
        // complete replacement can fit, then make the explicit requested overwrite.
        auto *space = storageInfo();
        if (quint64(size) > space->FreeSpaceInBytes) {
            throw Failure{
                MtpStorage::tr("There is not enough free space for this file on the Kindle.")};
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
            throw Failure{MtpStorage::tr(
                "The file transfer did not finish. Reconnect your Kindle and retry this step.")};
        }
        const auto confirmed = child(parent, QFileInfo(path).fileName());
        if (!confirmed.id || confirmed.directory || confirmed.size != quint64(size)) {
            throw Failure{
                MtpStorage::tr("The Kindle did not confirm the transferred file’s size.")};
        }
    }

    void remove(const StorageEntry &expected) override
    {
        m_context.check();
        if (expected.path.isEmpty() || expected.path == "." || !expected.exists()) {
            throw Failure{MtpStorage::tr(
                "The storage entry changed before removal. Its contents were left untouched.")};
        }
        writable();
        const auto object = find(expected.path);
        const auto actual = convert(expected.path, object);
        if (actual.identity != expected.identity || actual.kind != expected.kind ||
            actual.size != expected.size) {
            throw Failure{MtpStorage::tr(
                "The storage entry changed before removal. Its contents were left untouched.")};
        }
        if (!object.directory) {
            erase(object);
            return;
        }
        if (!list(object.id).isEmpty()) {
            throw Failure{MtpStorage::tr("Only an empty storage folder can be removed.")};
        }
        requirePresent();
        if (LIBMTP_Delete_Object(m_device.get(), object.id) != 0 || find(expected.path).id) {
            logErrors("DeleteEmptyFolder");
            throw Failure{
                MtpStorage::tr("The Kindle did not confirm removal of the empty storage folder.")};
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
            throw Failure{MtpStorage::tr("The Kindle’s MTP storage could not be read.")};
        }
        int candidates = 0;
        for (auto *item = m_device->storage; item; item = item->next) {
            if (item->MaxCapacity > 0) {
                ++candidates;
                m_storageId = item->id;
            }
        }
        if (candidates != 1 || !m_storageId) {
            throw Failure{
                MtpStorage::tr("Oxygen needs one identifiable Kindle storage area. This MTP "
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
                    record.session = pairing;
                    break;
                }
            } catch (const Failure &) {
                LIBMTP_Clear_Errorstack(m_device.get());
            }
        }
        record.details.storageId = m_storageId;
        record.details.sessionId = m_number;
        record.storageKey = QString("mtp-session:%1:%2").arg(m_number).arg(m_storageId);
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
            throw Failure{MtpStorage::tr(
                "The Kindle’s available MTP storage could not be read. Reconnect it and retry.")};
        }
        for (auto *item = m_device->storage; item; item = item->next) {
            if (item->id == m_storageId) {
                return item;
            }
        }
        throw Failure{MtpStorage::tr("The Kindle’s selected MTP storage is no longer available.")};
    }

    void writable()
    {
        auto *item = storageInfo();
        if (item->AccessCapability != 0 || item->MaxCapacity == 0 ||
            item->MaxCapacity > quint64(std::numeric_limits<qint64>::max()) ||
            item->FreeSpaceInBytes > item->MaxCapacity) {
            throw Failure{MtpStorage::tr("The Kindle did not report writable storage with reliable "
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
            throw Failure{MtpStorage::tr(
                "Oxygen could not read a folder on the Kindle over MTP. Reconnect it and retry.")};
        }
        if (invalid) {
            throw Failure{MtpStorage::tr("The Kindle returned an unsupported MTP folder listing.")};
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
                    throw Failure{MtpStorage::tr("The Kindle contains duplicate file names. Oxygen "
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
            throw Failure{MtpStorage::tr("The storage path is unsafe.")};
        }
        Object object;
        const auto parts = path.split('/');
        for (qsizetype i = 0; i < parts.size(); ++i) {
            object = child(object.id, parts[i]);
            if (!object.id) {
                return {};
            }
            if (i + 1 < parts.size() && !object.directory) {
                throw Failure{
                    MtpStorage::tr("A file is blocking a required folder on the Kindle.")};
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
            throw Failure{MtpStorage::tr("The storage folder path is unsafe.")};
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
                        MtpStorage::tr("Oxygen could not create a required folder on the Kindle.")};
                }
                object = child(parent, part);
                if (object.id != id || !object.directory) {
                    throw Failure{MtpStorage::tr("The Kindle did not confirm the new folder.")};
                }
            }
            if (!object.directory) {
                throw Failure{
                    MtpStorage::tr("A file is blocking a required folder on the Kindle.")};
            }
            parent = object.id;
        }
        return parent;
    }

    struct Transfer {
        const StorageJobContext &context;

        explicit Transfer(const StorageJobContext &job) : context(job) {}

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
                MtpStorage::tr("A required Kindle file is missing or too large to check safely.")};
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
            throw Failure{MtpStorage::tr("Oxygen could not read a required file from the Kindle.")};
        }
        return transfer.bytes;
    }

    void erase(const Object &object)
    {
        requirePresent();
        if (!object.id || object.directory) {
            throw Failure{
                MtpStorage::tr("Only the expected regular files can be removed from the Kindle.")};
        }
        if (LIBMTP_Delete_Object(m_device.get(), object.id) != 0) {
            logErrors("DeleteObject");
            throw Failure{MtpStorage::tr(
                "Oxygen could not remove a file from the Kindle. Reconnect it and retry.")};
        }
        if (child(object.parent, object.name).id) {
            throw Failure{MtpStorage::tr("The Kindle did not confirm that the file was removed.")};
        }
    }

    QString readFirmware()
    {
        QString firmware;
        try {
            const auto version = find(QLatin1StringView(KindleStorageMetadata::versionFile));
            if (version.id && !version.directory &&
                version.size <= KindleStorageMetadata::maxVersionBytes) {
                firmware = KindleStorageMetadata::parseFirmware(
                    read(version, KindleStorageMetadata::maxVersionBytes));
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
            throw Failure{MtpStorage::tr("The Kindle reported an invalid file size.")};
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
    DesktopMtpSession(GvfsMtpMount mount,
                      MtpStatus &fields,
                      StorageJobContext &context,
                      quint64 number)
        : MtpSession(mount.usb, fields, context), m_mount(std::move(mount)),
          m_storage(m_mount, context)
    {
        record.details.sessionId = number;
        record.storageKey = QString("gvfs-mtp:%1").arg(number);
        record.session = m_mount.pairingSession;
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
    MtpRecords discover(bool enabled,
                        const QString &selected,
                        const QList<UsbKindle> &inventory,
                        bool retryFailed,
                        const std::shared_ptr<std::atomic_bool> &cancelled)
    {
        m_context = {cancelled, {}};
#ifdef OXYGEN_HAS_LIBMTP
        if (!enabled) {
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
        MtpRecords result;
        for (const auto &[id, connection] : m_connections) {
            if (connection.status.detected())
                result.insert(id, connection.status);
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
        auto &connection = selected(binding);
        auto &session = *connection.session;
        try {
            session.requirePresent();
            if (!session.mounted()) {
                throw Failure{MtpStorage::tr(
                    "The selected MTP storage session changed. Refresh the device and retry.")};
            }
            work(session.storage(), m_context);
            m_context.check();
        } catch (...) {
            connection.reset();
            throw;
        }
#else
        Q_UNUSED(binding)
        Q_UNUSED(work)
        throw Failure{MtpStorage::tr("MTP storage is not available on this platform.")};
#endif
    }

    void release(const StorageBinding &binding, StorageJobContext context)
    {
        m_context = std::move(context);
#ifdef OXYGEN_HAS_LIBMTP
        m_context.check();
        auto &connection = selected(binding);
        connection.session->eject();
        connection.close(MtpStatus::Released);
        connection.status.message =
            MtpStorage::tr("Oxygen has released this Kindle’s MTP connection.");
#else
        Q_UNUSED(binding)
        throw Failure{MtpStorage::tr("MTP storage is not available on this platform.")};
#endif
    }

  private:
    StorageJobContext m_context;
    QString m_selected;

#ifdef OXYGEN_HAS_LIBMTP
    bool m_initialized = false;
    quint64 m_nextSession = 0;

    struct Connection {
        MtpStatus status;
        std::unique_ptr<MtpSession> session;

        void reset(MtpStatus::State state = MtpStatus::Unprobed)
        {
            session.reset();
            const auto instance = status.connection;
            status = {};
            status.connection = instance;
            status.state = state;
        }

        void close(MtpStatus::State state)
        {
            session.reset();
            status.state = state;
            status.storageKey.clear();
            status.details.capacity.writable = false;
            status.message.clear();
        }

        void unavailable(const QString &error)
        {
            if (status.message != error)
                DiagnosticLog::instance().record("ERROR", "mtp.connection", error);
            reset(MtpStatus::Unavailable);
            status.message = error;
        }
    };

    // The session writes capacity updates into its own stable map entry.
    std::map<QString, Connection> m_connections;

    Connection &selected(const StorageBinding &binding)
    {
        auto it = m_connections.find(binding.deviceId);
        if (it == m_connections.end() || !it->second.session || binding.storageKey.isEmpty() ||
            it->second.status.storageKey != binding.storageKey) {
            throw Failure{MtpStorage::tr(
                "The selected MTP storage session changed. Refresh the device and retry.")};
        }
        return it->second;
    }

#ifdef Q_OS_LINUX
    bool useDesktopMount(const UsbKindle &usb, Connection &connection)
    {
        try {
            auto mount = mountedGvfsMtp(usb);
            if (!mount)
                return false;
            if (usb.id == m_selected) {
                connection.reset();
                connection.session = std::make_unique<DesktopMtpSession>(
                    std::move(*mount), connection.status, m_context, ++m_nextSession);
            } else {
                connection.reset(MtpStatus::Idle);
            }
        } catch (const Failure &error) {
            connection.unavailable(error.message);
        }
        return true;
    }
#endif

    void probeDirect(const QList<UsbKindle> &pending)
    {
        LIBMTP_raw_device_t *raw = nullptr;
        int count = 0;
        const auto detected = LIBMTP_Detect_Raw_Devices(&raw, &count);
        const std::unique_ptr<LIBMTP_raw_device_t, decltype(&free)> owner(raw, free);
        const auto enumerationError =
            MtpStorage::tr("Oxygen could not enumerate MTP devices. Check USB permissions and "
                           "close other file-transfer apps.");
        if (detected != LIBMTP_ERROR_NONE && detected != LIBMTP_ERROR_NO_DEVICE_ATTACHED) {
            DiagnosticLog::instance().record("ERROR", "mtp", enumerationError);
            count = 0;
        }
        for (const auto &usb : pending) {
            m_context.check();
            auto &connection = m_connections.at(usb.id);
            LIBMTP_raw_device_t *match = nullptr;
            for (int i = 0; i < count; ++i) {
                if (raw[i].device_entry.vendor_id == UsbKindle::amazonVendorId &&
                    usb.busNumber == raw[i].bus_location && usb.deviceAddress == raw[i].devnum) {
                    match = &raw[i];
                    break;
                }
            }
            if (!match) {
                if (connection.status.detected())
                    connection.unavailable(enumerationError);
                else
                    connection.reset(MtpStatus::NoMtp);
                continue;
            }
            if (usb.id != m_selected) {
                connection.reset(MtpStatus::Idle);
                continue;
            }
            connection.reset();
            try {
                connection.session = std::make_unique<DirectMtpSession>(
                    *match, usb, connection.status, m_context, m_nextSession);
            } catch (const Failure &error) {
                connection.unavailable(error.message);
            }
        }
    }

    void updateConnections(const QList<UsbKindle> &devices)
    {
        QSet<QString> present;
        for (const auto &usb : devices) {
            present.insert(usb.id);
            auto &connection = m_connections[usb.id];
            if (connection.status.connection != usb.connectionId) {
                connection.reset();
                connection.status.connection = usb.connectionId;
            } else if (connection.session) {
                if (!connection.session->mounted())
                    connection.reset();
                else if (usb.id != m_selected)
                    connection.close(MtpStatus::Idle);
            }
        }
        for (auto it = m_connections.begin(); it != m_connections.end();) {
            if (!present.contains(it->first))
                it = m_connections.erase(it);
            else
                ++it;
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
            auto &connection = m_connections.at(usb.id);
            const auto state = connection.status.state;
            if (state == MtpStatus::Released || state == MtpStatus::Ready || !usb.busNumber ||
                !usb.deviceAddress)
                continue;

            const bool probe = state == MtpStatus::Unprobed || retryFailed ||
                               (selectionChanged && usb.id == selected);
#ifdef Q_OS_LINUX
            // A desktop automount can finish after the initial USB probe.
            const bool waiting = usb.id == selected &&
                                 (state == MtpStatus::NoMtp || state == MtpStatus::Unavailable);
            if ((probe || waiting) && useDesktopMount(usb, connection))
                continue;
#endif
            if (probe)
                pending.append(usb);
        }
        if (!pending.isEmpty())
            probeDirect(pending);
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
    MtpRecords devices;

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

std::optional<MtpStatus> MtpStorage::status(const QString &id, const QString &connection) const
{
    const auto it = m_private->devices.constFind(id);
    if (it == m_private->devices.cend() || it->connection != connection)
        return std::nullopt;
    return *it;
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
