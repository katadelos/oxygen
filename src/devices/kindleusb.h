#ifndef OXYGEN_KINDLEUSB_H
#define OXYGEN_KINDLEUSB_H
#include <QList>
#include <QString>

class QJsonObject;

namespace KindleStorageMetadata
{
inline constexpr char pairingFile[] = "gold/oxygen.json";
inline constexpr QLatin1StringView pairingFiles[] = {QLatin1StringView(pairingFile),
                                                     QLatin1StringView(".oxygen-pairing.json")};
QString parseFirmware(const QByteArray &bytes);
inline constexpr char versionFile[] = "system/version.txt";
inline constexpr qint64 maxPairingBytes = 4096;
inline constexpr qint64 maxVersionBytes = 4096;
inline constexpr char readyStatus[] = "ready";
} // namespace KindleStorageMetadata

struct UsbKindle {
    static constexpr quint16 amazonVendorId = 0x1949;

    QString id;
    QString connectionId;
    QString modelId;
    QString modelCode;
    QString vendorId;
    QString productId;
    QString usbRevision;
    bool serialPresent = false;
    // Native coordinates for matching the separately enumerated MTP interface.
    quint32 busNumber = 0;
    quint8 deviceAddress = 0;
};

struct KindleStorageModel {
    QString modelId;
    QString evidence;
    qint64 storageBytes = 0;
};

struct KindleModelOption {
    QString id;
    QString label;
};

// Pure catalog lookups; full serial numbers are never exposed or persisted.
bool validKindleSerialCatalog(const QJsonObject &document);
QList<KindleModelOption> knownKindleModels();
QString kindleModelLabel(const QString &id);
QString modelFromSerial(const QString &serial, QString *modelCode = nullptr);

QString usbKindleIdForSerial(const QString &value);
QString oxygenPairingSession(const QByteArray &metadata);
QList<UsbKindle> connectedUsbKindles();
QString usbKindleForDisk(const QByteArray &device);
QString usbKindleConnectionForDisk(const QByteArray &device);
// Identify a serial-less KT3 by USB/SCSI ancestry and whole-device capacity.
KindleStorageModel
usbKindleStorageModel(const QByteArray &device, const QByteArray &filesystem, const UsbKindle &usb);

#endif // OXYGEN_KINDLEUSB_H
