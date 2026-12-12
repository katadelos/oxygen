#include "kindleusb.h"

#include "catalog/catalogdata.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#ifdef Q_OS_LINUX
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <limits>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#endif

namespace
{
const QString amazonVendorHex = QString::number(UsbKindle::amazonVendorId, 16);

// USB-storage IDs identify a Kindle even when it omits its serial number.
bool storageProduct(const QString &id)
{
    return id == "0001" || id == "0002" || id == "0004" || id == "0324";
}

struct SerialCatalog {
    QList<KindleModelOption> models;
    QHash<QString, QString> codes;
};

bool addSerialCodes(SerialCatalog &catalog, const QJsonObject &model, const QString &id)
{
    for (const auto &format : {QStringLiteral("hex"), QStringLiteral("base32")}) {
        for (const auto &value : model.value(format + "Codes").toArray()) {
            const QString code = value.toString();
            const QString key = format + ':' + code;
            if (code.isEmpty() || catalog.codes.contains(key)) {
                qWarning("Invalid or duplicate code in the Kindle serial catalog");
                return false;
            }
            catalog.codes.insert(key, id);
        }
    }
    return true;
}

SerialCatalog parseSerialCatalog(const QJsonObject &document)
{
    SerialCatalog result;
    QSet<QString> modelIds;
    for (const auto &item : document.value("models").toArray()) {
        const auto model = item.toObject();
        const QString id = model.value("id").toString();
        const QString label = model.value("label").toString();
        if (id.isEmpty() || label.isEmpty() || modelIds.contains(id)) {
            qWarning("Invalid model in the Kindle serial catalog");
            return SerialCatalog();
        }
        modelIds.insert(id);
        result.models.append({id, label});
        if (!addSerialCodes(result, model, id)) {
            return {};
        }
    }
    return result;
}

const SerialCatalog &serialCatalog()
{
    if (!CatalogData::available()) {
        static const SerialCatalog pending;
        return pending;
    }
    static const SerialCatalog catalog =
        parseSerialCatalog(CatalogData::document(QStringLiteral("kindle-serials.json")));
    return catalog;
}
} // namespace

bool validKindleSerialCatalog(const QJsonObject &document)
{
    return !parseSerialCatalog(document).models.isEmpty();
}

QList<KindleModelOption> knownKindleModels()
{
    return serialCatalog().models;
}

QString kindleModelLabel(const QString &id)
{
    for (const auto &model : serialCatalog().models) {
        if (model.id == id) {
            return model.label;
        }
    }
    return {};
}

QString modelFromSerial(const QString &serial, QString *modelCode)
{
    if (modelCode) {
        modelCode->clear();
    }
    static const QRegularExpression valid(QStringLiteral("^[A-Z0-9]{16}$"));
    const QString normalized = serial.trimmed().toUpper();
    if (!valid.match(normalized).hasMatch()) {
        return {};
    }
    QString format;
    QString code;
    if (normalized.startsWith('B') || normalized.startsWith('9')) {
        format = "hex";
        code = normalized.mid(2, 2);
        for (const QChar ch : code) {
            if (!QStringLiteral("0123456789ABCDEF").contains(ch)) {
                return {};
            }
        }
    } else if (normalized.startsWith('G')) {
        format = "base32";
        code = normalized.mid(3, 3);
        // KindleTool's alphabet includes L and U, and excludes I, O, Y and Z.
        for (const QChar ch : code) {
            if (!QStringLiteral("0123456789ABCDEFGHJKLMNPQRSTUVWX").contains(ch)) {
                return {};
            }
        }
    } else {
        return {};
    }
    if (modelCode) {
        *modelCode = code;
    }
    // Keep the encodings separate: G-prefix codes never alias old hexadecimal IDs.
    return serialCatalog().codes.value(format + ':' + code);
}

QString usbKindleIdForSerial(const QString &value)
{
    const QString serial = value.trimmed().toUpper();
    if (serial.isEmpty()) {
        return {};
    }
    // Stable across desktop sessions without storing the reader's serial number.
    return QStringLiteral("usb:") +
           QString::fromLatin1(QCryptographicHash::hash(serial.toUtf8(), QCryptographicHash::Sha256)
                                   .toHex()
                                   .left(32));
}

QString KindleStorageMetadata::parseFirmware(const QByteArray &bytes)
{
    // Stock filesystems_setup renders /etc/prettyversion.txt into the USB-visible
    // system/version.txt, e.g. "Kindle 5.4.0 (206145 050)". The numbers in brackets
    // are build metadata, not a device code. Only the dotted firmware is extracted.
    QString content = QString::fromUtf8(bytes).trimmed();
    if (content.startsWith(QChar::ByteOrderMark)) {
        content.remove(0, 1);
    }
    static const QRegularExpression version(QStringLiteral(
        "\\AKindle[ \\t]+([0-9]{1,2}(?:\\.[0-9]{1,2}){1,5})(?:[ \\t]+\\([^\\r\\n()]*\\))?\\z"));
    const auto match = version.match(content);
    return match.hasMatch() ? match.captured(1) : QString();
}

QString oxygenPairingSession(const QByteArray &metadata)
{
    if (metadata.size() > KindleStorageMetadata::maxPairingBytes) {
        return {};
    }
    const auto record = QJsonDocument::fromJson(metadata).object();
    const auto session = record.value("session").toString();
    static const QRegularExpression identifier("\\A[0-9a-f]{32}\\z");
    return record.value("schema").toDouble() == 1 && identifier.match(session).hasMatch()
               ? session
               : QString();
}

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>

namespace
{
QString stringProperty(io_registry_entry_t entry, CFStringRef key)
{
    CFTypeRef value = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    QString result;
    if (value && CFGetTypeID(value) == CFStringGetTypeID()) {
        result = QString::fromCFString(static_cast<CFStringRef>(value));
    }
    if (value) {
        CFRelease(value);
    }
    return result;
}

qint64 numberProperty(io_registry_entry_t entry, CFStringRef key)
{
    CFTypeRef value = IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0);
    qint64 result = 0;
    if (value && CFGetTypeID(value) == CFNumberGetTypeID()) {
        CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &result);
    }
    if (value) {
        CFRelease(value);
    }
    return result;
}

QString registryId(io_registry_entry_t entry)
{
    const QString serial = stringProperty(entry, CFSTR("USB Serial Number")).trimmed();
    if (!serial.isEmpty()) {
        return usbKindleIdForSerial(serial);
    }
    uint64_t id = 0;
    return IORegistryEntryGetRegistryEntryID(entry, &id) == KERN_SUCCESS
               ? QStringLiteral("usb-entry:%1").arg(id)
               : QString();
}
} // namespace
#endif

#ifdef Q_OS_LINUX
namespace
{
QString sysfsText(const QString &directory, const char *name)
{
    QFile file(directory + '/' + QLatin1String(name));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    constexpr qsizetype maxAttributeBytes = 512;
    const QByteArray bytes = file.read(maxAttributeBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > maxAttributeBytes)
        return {};
    return QString::fromUtf8(bytes).trimmed();
}

UsbKindle linuxUsbKindle(const QString &directory)
{
    if (!directory.startsWith("/sys/devices/") ||
        sysfsText(directory, "idVendor") != amazonVendorHex)
        return {};
    const QString serial = sysfsText(directory, "serial");
    const QString product = sysfsText(directory, "product");
    // Kindle USB-storage IDs recorded by calibre's KINDLE/KINDLE2 drivers.
    // These identify a Kindle, not its model: some devices omit their serial
    // and advertise only "Internal Storage".
    const bool knownStorageProduct = storageProduct(sysfsText(directory, "idProduct"));
    UsbKindle result;
    result.vendorId = amazonVendorHex;
    result.productId = sysfsText(directory, "idProduct");
    result.usbRevision = sysfsText(directory, "bcdDevice");
    result.serialPresent = !serial.isEmpty();
    result.modelId = modelFromSerial(serial, &result.modelCode);
    if (result.modelId.isEmpty() &&
        (product.contains("Fire", Qt::CaseInsensitive) ||
         (!knownStorageProduct && !product.contains("Kindle", Qt::CaseInsensitive))))
        return {};
    result.busNumber = sysfsText(directory, "busnum").toUInt();
    result.deviceAddress = quint8(sysfsText(directory, "devnum").toUInt());
    // The kernel assigns a new device address on re-enumeration. A port path
    // alone could otherwise retain the previous device's state after a swap.
    result.connectionId = QStringLiteral("usb-path:%1:%2:%3")
                              .arg(directory)
                              .arg(result.busNumber)
                              .arg(result.deviceAddress);
    if (serial.isEmpty())
        result.id = result.connectionId;
    else
        result.id = usbKindleIdForSerial(serial);
    return result;
}

UsbKindle linuxUsbKindleForDisk(const QByteArray &device)
{
    if (!device.startsWith("/dev/"))
        return {};
    struct stat info{};
    if (::stat(device.constData(), &info) != 0 || !S_ISBLK(info.st_mode))
        return {};
    const QString link =
        QStringLiteral("/sys/dev/block/%1:%2").arg(major(info.st_rdev)).arg(minor(info.st_rdev));
    QString directory = QFileInfo(link).canonicalFilePath();
    while (directory.startsWith("/sys/devices/")) {
        const auto usb = linuxUsbKindle(directory);
        if (!usb.id.isEmpty())
            return usb;
        directory = QFileInfo(directory).path();
    }
    return {};
}
} // namespace
#endif

namespace
{
#ifdef Q_OS_MACOS
UsbKindle macUsbKindle(io_service_t entry)
{
    const QString product = stringProperty(entry, CFSTR("USB Product Name"));
    if (numberProperty(entry, CFSTR("idVendor")) == UsbKindle::amazonVendorId) {
        UsbKindle device;
        device.vendorId = amazonVendorHex;
        device.productId = QStringLiteral("%1").arg(
            numberProperty(entry, CFSTR("idProduct")), 4, 16, QLatin1Char('0'));
        device.usbRevision = QStringLiteral("%1").arg(
            numberProperty(entry, CFSTR("bcdDevice")), 4, 16, QLatin1Char('0'));
        const QString serial = stringProperty(entry, CFSTR("USB Serial Number"));
        device.serialPresent = !serial.trimmed().isEmpty();
        device.modelId = modelFromSerial(serial, &device.modelCode);
        if (!device.modelId.isEmpty() || (!product.contains("Fire", Qt::CaseInsensitive) &&
                                          (storageProduct(device.productId) ||
                                           product.contains("Kindle", Qt::CaseInsensitive)))) {
            device.id = registryId(entry);
            uint64_t connection = 0;
            if (IORegistryEntryGetRegistryEntryID(entry, &connection) == KERN_SUCCESS) {
                device.connectionId = QStringLiteral("usb-entry:%1").arg(connection);
            }
            device.busNumber = quint32(numberProperty(entry, CFSTR("locationID"))) >> 24;
            device.deviceAddress = quint8(numberProperty(entry, CFSTR("USB Address")));
            if (!device.id.isEmpty()) {
                return device;
            }
        }
    }
    return {};
}
#endif

} // namespace

QList<UsbKindle> connectedUsbKindles()
{
    QList<UsbKindle> result;
#ifdef Q_OS_MACOS
    io_iterator_t iterator = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(
            kIOMainPortDefault, IOServiceMatching("IOUSBHostDevice"), &iterator) != KERN_SUCCESS) {
        return result;
    }
    while (const io_service_t entry = IOIteratorNext(iterator)) {
        const auto device = macUsbKindle(entry);
        if (!device.id.isEmpty()) {
            result.append(device);
        }
        IOObjectRelease(entry);
    }
    IOObjectRelease(iterator);
#elif defined(Q_OS_LINUX)
    const QDir devices(QStringLiteral("/sys/bus/usb/devices"));
    for (const auto &entry : devices.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto device = linuxUsbKindle(entry.canonicalFilePath());
        if (!device.id.isEmpty()) {
            result.append(device);
        }
    }
#endif
    return result;
}

QString usbKindleForDisk(const QByteArray &device)
{
#ifdef Q_OS_MACOS
    const QByteArray bsd = device.mid(device.lastIndexOf('/') + 1);
    io_registry_entry_t entry = IOServiceGetMatchingService(
        kIOMainPortDefault, IOBSDNameMatching(kIOMainPortDefault, 0, bsd.constData()));
    while (entry) {
        if (IOObjectConformsTo(entry, "IOUSBHostDevice") &&
            numberProperty(entry, CFSTR("idVendor")) == UsbKindle::amazonVendorId) {
            const QString id = registryId(entry);
            IOObjectRelease(entry);
            return id;
        }
        io_registry_entry_t parent = IO_OBJECT_NULL;
        const auto status = IORegistryEntryGetParentEntry(entry, kIOServicePlane, &parent);
        IOObjectRelease(entry);
        entry = status == KERN_SUCCESS ? parent : IO_OBJECT_NULL;
    }
#elif defined(Q_OS_LINUX)
    // Resolve kernel block identity, rather than trusting labels or assuming a
    // /dev/sdX naming scheme. Partitions share their parent's USB ancestry.
    return linuxUsbKindleForDisk(device).id;
#else
    Q_UNUSED(device);
#endif
    return {};
}

QString usbKindleConnectionForDisk(const QByteArray &device)
{
#ifdef Q_OS_LINUX
    return linuxUsbKindleForDisk(device).connectionId;
#else
    Q_UNUSED(device);
    return {};
#endif
}

KindleStorageModel
usbKindleStorageModel(const QByteArray &device, const QByteArray &filesystem, const UsbKindle &usb)
{
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    // Some KT3s omit their serial when exporting USB storage.
    if (usb.serialPresent || !usb.modelId.isEmpty() || usb.id.isEmpty() ||
        usb.vendorId != amazonVendorHex || usb.productId != "0004" || usb.usbRevision != "0310") {
        return {};
    }
    const auto format = filesystem.toLower();
    if ((format != "vfat" && format != "msdos" && format != "exfat") ||
        !device.startsWith("/dev/") || usbKindleForDisk(device) != usb.id) {
        return {};
    }
    qint64 storageBytes = 0;
    QString vendor;
    QString model;
    QString revision;
#ifdef Q_OS_MACOS
    const QByteArray bsd = device.mid(device.lastIndexOf('/') + 1);
    io_registry_entry_t entry = IOServiceGetMatchingService(
        kIOMainPortDefault, IOBSDNameMatching(kIOMainPortDefault, 0, bsd.constData()));
    // Walk this disk's ancestry: whole exported LUN, SCSI inquiry, then USB.
    while (entry) {
        if (IOObjectConformsTo(entry, "IOUSBHostDevice")) {
            IOObjectRelease(entry);
            break;
        }
        if (IOObjectConformsTo(entry, "IOMedia")) {
            CFTypeRef whole =
                IORegistryEntryCreateCFProperty(entry, CFSTR("Whole"), kCFAllocatorDefault, 0);
            if (whole && CFEqual(whole, kCFBooleanTrue)) {
                storageBytes = numberProperty(entry, CFSTR("Size"));
            }
            if (whole) {
                CFRelease(whole);
            }
        }
        if (IOObjectConformsTo(entry, "IOSCSILogicalUnitNub")) {
            vendor = stringProperty(entry, CFSTR("Vendor Identification")).trimmed();
            model = stringProperty(entry, CFSTR("Product Identification")).trimmed();
            revision = stringProperty(entry, CFSTR("Product Revision Level")).trimmed();
        }
        io_registry_entry_t parent = IO_OBJECT_NULL;
        const auto status = IORegistryEntryGetParentEntry(entry, kIOServicePlane, &parent);
        IOObjectRelease(entry);
        entry = status == KERN_SUCCESS ? parent : IO_OBJECT_NULL;
    }
#else
    if (usb.busNumber == 0 || usb.deviceAddress == 0)
        return {};
    struct stat info{};
    if (::stat(device.constData(), &info) != 0 || !S_ISBLK(info.st_mode))
        return {};
    const QString link =
        QStringLiteral("/sys/dev/block/%1:%2").arg(major(info.st_rdev)).arg(minor(info.st_rdev));
    QString disk = QFileInfo(link).canonicalFilePath();
    if (!disk.startsWith("/sys/devices/"))
        return {};
    // Linux reports block size in 512-byte sectors, including on devices whose
    // logical sector size differs. Use the whole exported LUN, not filesystem
    // free space, FAT overhead, or one partition's capacity.
    if (QFileInfo::exists(disk + "/partition"))
        disk = QFileInfo(disk).path();
    if (QFileInfo::exists(disk + "/partition") || sysfsText(disk, "dev").isEmpty())
        return {};
    bool validSize = false;
    const quint64 sectors = sysfsText(disk, "size").toULongLong(&validSize);
    constexpr quint64 sectorBytes = 512;
    if (!validSize || sectors == 0 ||
        sectors > quint64(std::numeric_limits<qint64>::max()) / sectorBytes)
        return {};
    storageBytes = qint64(sectors * sectorBytes);
    const QString scsi = QFileInfo(disk + "/device").canonicalFilePath();
    if (!scsi.startsWith("/sys/devices/") || !disk.startsWith(scsi + '/'))
        return {};
    vendor = sysfsText(scsi, "vendor");
    model = sysfsText(scsi, "model");
    revision = sysfsText(scsi, "rev");
#endif
    if (vendor != "Kindle" || model != "Internal Storage" || revision != "0310" ||
        storageBytes < 2'800'000'000LL || storageBytes > 3'700'000'000LL ||
        kindleModelLabel(QStringLiteral("KT3")).isEmpty()) {
        return {};
    }
    // A detach or replacement during the metadata reads invalidates the match.
    if (usbKindleForDisk(device) != usb.id) {
        return {};
    }
    return {QStringLiteral("KT3"), QStringLiteral("heisenberg-usb-storage"), storageBytes};
#else
    Q_UNUSED(device);
    Q_UNUSED(filesystem);
    Q_UNUSED(usb);
    return {};
#endif
}
