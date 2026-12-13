#ifndef OXYGEN_DEVICEENTRY_H
#define OXYGEN_DEVICEENTRY_H

#include "devices/kindledetector.h"
#include "gold/agentstatus.h"

// One row in Devices, including any storage and SSH connections for this pairing.
struct DeviceEntry {
    Q_GADGET
    Q_PROPERTY(QString readerId MEMBER readerId)
    Q_PROPERTY(QString model MEMBER model)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(QString firmware MEMBER firmware)
    Q_PROPERTY(bool firmwareEntered MEMBER firmwareEntered)
    Q_PROPERTY(QString connection MEMBER connection)
    Q_PROPERTY(QString connectionError MEMBER connectionError)
    Q_PROPERTY(bool online MEMBER online)
    Q_PROPERTY(bool managed MEMBER managed)
    Q_PROPERTY(bool current MEMBER current)
    Q_PROPERTY(bool paired MEMBER paired)
    Q_PROPERTY(bool setupComplete MEMBER setupComplete)
    Q_PROPERTY(QString pairingId READ pairingId)
    Q_PROPERTY(QString pairingCode READ pairingCode)
    Q_PROPERTY(bool duplicateName MEMBER duplicateName)
  public:
    QString readerId, model, name, firmware, connection, connectionError;
    bool firmwareEntered = false;
    bool online = false, managed = false, current = false;
    bool paired = false, setupComplete = false, duplicateName = false;
    PairedDevice pairing;

    QString pairingId() const { return pairing.id; }

    QString pairingCode() const { return pairing.session.right(6).toUpper(); }
};

struct DeviceEntries {
    QList<DeviceEntry> rows;
    DeviceEntry current, failed;
    QString connectedName, shortName;
    bool hasSetup = false;
    static DeviceEntries collect(const QList<DeviceInfo> &readers,
                                 const QString &selected,
                                 const DeviceInfo *observed,
                                 const QList<PairedDevice> &pairings,
                                 const AgentStatus &agent);
    static QString readerName(const DeviceInfo &reader);
};

#endif
