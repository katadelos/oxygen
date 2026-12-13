#ifndef OXYGEN_AGENT_STATUS_H
#define OXYGEN_AGENT_STATUS_H

#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantMap>

struct SetupRequest {
    QString method;
    QString model;
    QString firmware;
    QStringList apps;
    QString bundleUrl;
};

// Local, already validated staging input. JSON exists only in the bundle files.
struct StagedFile {
    QString source;
    QString localRoot;
    QString destination;
    bool allowEmpty = false;
    bool appendLines = false;
};

struct StagedPayload {
    QStringList directories;
    QList<StagedFile> files;
};

struct DownloadStatus {
    Q_GADGET
    Q_PROPERTY(bool busy MEMBER busy)
    Q_PROPERTY(bool ready MEMBER ready)
    Q_PROPERTY(QString error MEMBER error)
    Q_PROPERTY(QString summary MEMBER summary)
  public:
    bool busy = false;
    bool ready = false;
    QString error;
    QString summary;
};

struct PairedDevice {
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString model MEMBER model)
    Q_PROPERTY(QString session MEMBER session)
    Q_PROPERTY(QString label MEMBER label)
    Q_PROPERTY(QString firmware MEMBER firmware)
    Q_PROPERTY(bool setupComplete MEMBER setupComplete)
  public:
    QString id, model, session, label, firmware;
    bool setupComplete = false;

    bool operator==(const PairedDevice &other) const
    {
        return id == other.id && model == other.model && session == other.session &&
               label == other.label && firmware == other.firmware &&
               setupComplete == other.setupComplete;
    }
};

// Facts observed by the desktop client. The operation controller decides the
// user journey; no status update starts another setup or management operation.
struct AgentStatus {
    Q_GADGET
    Q_PROPERTY(bool prepared MEMBER prepared)
    Q_PROPERTY(bool verified MEMBER verified)
    Q_PROPERTY(bool connected MEMBER connected)
    Q_PROPERTY(bool appsInstalled MEMBER appsInstalled)
    Q_PROPERTY(bool finished MEMBER finished)
    Q_PROPERTY(bool restoringStorage MEMBER restoringStorage)
    Q_PROPERTY(bool paired MEMBER paired)
    Q_PROPERTY(bool setupComplete MEMBER setupComplete)
    Q_PROPERTY(bool reconnecting MEMBER reconnecting)
    Q_PROPERTY(bool catalogueKnown MEMBER catalogueKnown)
    Q_PROPERTY(bool opkgInstalled MEMBER opkgInstalled)
    Q_PROPERTY(bool scriptletsInstalled MEMBER scriptletsInstalled)
    Q_PROPERTY(QString error MEMBER error)
    Q_PROPERTY(QString summary MEMBER summary)
    Q_PROPERTY(QString deviceIdentity MEMBER deviceIdentity)
    Q_PROPERTY(QString connectionError MEMBER connectionError)
    Q_PROPERTY(QString session MEMBER session)
    Q_PROPERTY(QString method MEMBER method)
    Q_PROPERTY(QString model MEMBER model)
    Q_PROPERTY(QString firmware MEMBER firmware)
    Q_PROPERTY(QString platform MEMBER platform)
    Q_PROPERTY(QString goldVersion MEMBER goldVersion)
    Q_PROPERTY(QString oxideVersion MEMBER oxideVersion)
    Q_PROPERTY(QStringList installedApps MEMBER installedApps)
    Q_PROPERTY(bool inventoryKnown MEMBER inventoryKnown)
    Q_PROPERTY(QVariantMap requiredBy MEMBER requiredBy)
    Q_PROPERTY(QStringList essentialPackages MEMBER essentialPackages)
    Q_PROPERTY(QStringList requestedApps MEMBER requestedApps)
    Q_PROPERTY(QStringList availablePackages MEMBER availablePackages)
    Q_PROPERTY(QStringList expectedPackages MEMBER expectedPackages)
  public:
    bool prepared = false;
    bool verified = false;
    bool connected = false;
    bool appsInstalled = false;
    bool finished = false;
    bool restoringStorage = false;
    bool paired = false;
    bool setupComplete = false;
    bool reconnecting = false;
    bool catalogueKnown = false;
    bool opkgInstalled = false;
    bool scriptletsInstalled = false;
    QString error;
    QString summary;
    QString deviceIdentity;
    QString connectionError;
    QString session;
    QString method;
    QString model;
    QString firmware;
    QString platform;
    QString goldVersion;
    QString oxideVersion;
    QStringList installedApps;
    bool inventoryKnown = false;
    QVariantMap requiredBy;
    QStringList essentialPackages;
    QStringList requestedApps;
    QStringList availablePackages;
    QStringList expectedPackages;

    QStringList missingApps(QStringList apps) const
    {
        if (inventoryKnown) {
            apps.removeIf([this](const QString &id) { return installedApps.contains(id); });
        }
        return apps;
    }

    bool isCore(const QString &id) const
    {
        return expectedPackages.contains(id) || essentialPackages.contains(id);
    }

    bool canRemove(const QString &id) const
    {
        return inventoryKnown && installedApps.contains(id) && !isCore(id) &&
               requiredBy.value(id).toStringList().isEmpty();
    }

    void clearInventory()
    {
        inventoryKnown = false;
        installedApps.clear();
        requiredBy.clear();
        essentialPackages.clear();
    }

    void clearConnection()
    {
        connected = false;
        verified = false;
        appsInstalled = false;
        clearInventory();
    }
};

#endif
