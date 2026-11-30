#ifndef OXYGEN_SELECTIONMODEL_H
#define OXYGEN_SELECTIONMODEL_H
#include "catalog/appcatalog.h"
#include "gold/agentstatus.h"

#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantList>

class Preferences;
class DeviceJobs;

struct UnlockMethod {
    QString id, name, tooling;
    bool offline = false;
};

class SelectionModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString modelId READ modelId NOTIFY changed)
    Q_PROPERTY(QString firmware READ firmware NOTIFY changed)
    Q_PROPERTY(QString selectedMethod READ selectedMethod NOTIFY changed)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)
    Q_PROPERTY(QString methodName READ methodName NOTIFY changed)
    Q_PROPERTY(QString otaStatus READ otaStatus NOTIFY changed)
    Q_PROPERTY(QString fillerDetail READ fillerDetail NOTIFY changed)
    Q_PROPERTY(QString compatibilityTitle READ compatibilityTitle NOTIFY changed)
    Q_PROPERTY(QString compatibilityDetail READ compatibilityDetail NOTIFY changed)
    Q_PROPERTY(bool firmwareValid READ firmwareValid NOTIFY changed)
    Q_PROPERTY(bool compatible READ compatible NOTIFY changed)
    Q_PROPERTY(bool fillerRecommended READ fillerRecommended NOTIFY changed)
    Q_PROPERTY(bool fillerEnabled READ fillerEnabled NOTIFY changed)
    Q_PROPERTY(bool skipFiller READ skipFiller NOTIFY changed)
    Q_PROPERTY(bool nativeSetup READ nativeSetup NOTIFY changed)
    Q_PROPERTY(bool offlineMethod READ offlineMethod NOTIFY changed)
    Q_PROPERTY(bool kindle4 READ kindle4 NOTIFY changed)
    Q_PROPERTY(bool modelIdentified READ modelIdentified NOTIFY changed)
    Q_PROPERTY(QVariantList devices READ deviceChoices NOTIFY changed)
    Q_PROPERTY(QVariantList methods READ methodChoices NOTIFY changed)
    Q_PROPERTY(QVariantList tools READ appChoices NOTIFY appsChanged)
    Q_PROPERTY(bool selectionReady READ selectionReady NOTIFY appsChanged)
  public:
    SelectionModel(const Preferences &preferences, const DeviceJobs &jobs);

    bool kindle4() const { return m_modelId == "K4" || m_modelId == "K4B"; }

    bool modelIdentified() const { return !m_modelId.isEmpty() && m_modelId != "UNKNOWN"; }

    QVariantList appChoices() const;
    static QVariantList deviceChoices();
    QVariantList methodChoices() const;
    UnlockMethod method() const;

    QString modelId() const { return m_modelId; }

    QString firmware() const { return m_firmware; }

    QString selectedMethod() const { return m_selectedMethod; }

    QString deviceName() const;

    QString methodId() const { return method().id; }

    QString methodName() const { return method().name; }

    bool nativeSetup() const { return method().tooling == "opkg"; }

    bool offlineMethod() const { return method().offline; }

    bool firmwareValid() const;

    bool compatible() const { return !methodId().isEmpty(); }

    QString otaStatus() const;

    bool fillerRecommended() const { return otaStatus() == "supported"; }

    bool fillerEnabled() const;
    QString fillerDetail() const;

    bool skipFiller() const;

    QString compatibilityTitle() const;
    QString compatibilityDetail() const;

    const QStringList &selectedTools() const { return m_selectedTools; }

    bool selectionReady() const;
    void setDevice(const QString &id, const QString &firmware);
    void setSelectedMethod(const QString &id);
    bool setToolSelected(const QString &id, bool selected);
    void reset();
  signals:
    void changed();
    void appsChanged();

  private:
    QString unavailableReason(const AppCatalog::App &app, const AgentStatus &agent) const;
    bool selectable(const AppCatalog::App *app, const AgentStatus &agent) const;
    void removeUnavailable(const AgentStatus &agent);
    QString m_modelId, m_firmware, m_selectedMethod;
    const Preferences &m_preferences;
    const DeviceJobs &m_jobs;
    QStringList m_selectedTools;
};

#endif
