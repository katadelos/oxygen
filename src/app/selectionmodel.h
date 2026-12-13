#ifndef OXYGEN_SELECTIONMODEL_H
#define OXYGEN_SELECTIONMODEL_H
#include "catalog/appcatalog.h"
#include "catalog/unlockcatalog.h"
#include "gold/agentstatus.h"

#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantList>

class Preferences;
class DeviceJobs;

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
    Q_PROPERTY(QStringList selectedTools READ selectedTools NOTIFY selectedAppsChanged)
    Q_PROPERTY(QStringList selectedAppNames READ selectedAppNames NOTIFY selectedAppsChanged)
    Q_PROPERTY(QStringList categories READ categories NOTIFY appsChanged)
    Q_PROPERTY(QString devicePlatform READ devicePlatform NOTIFY changed)
    Q_PROPERTY(bool catalogLoading READ catalogLoading NOTIFY catalogChanged)
    Q_PROPERTY(QString catalogError READ catalogError NOTIFY catalogChanged)
    Q_PROPERTY(bool selectionReady READ selectionReady NOTIFY changed)
  public:
    SelectionModel(const Preferences &preferences, const DeviceJobs &jobs, AppCatalog &catalog);

    bool kindle4() const { return m_modelId == "K4" || m_modelId == "K4B"; }

    bool modelIdentified() const { return !m_modelId.isEmpty() && m_modelId != "UNKNOWN"; }

    const QVariantList &appChoices() const { return m_appChoices; }

    const QStringList &categories() const { return m_categories; }

    const QString &devicePlatform() const { return m_platform; }

    bool catalogLoading() const { return m_catalog.loading(); }

    QString catalogError() const { return m_catalog.error(); }

    Q_INVOKABLE void refreshCatalog() { m_catalog.refresh(); }

    bool canRemove(const QString &id) const;
    static QVariantList deviceChoices();

    const QVariantList &methodChoices() const { return m_methodChoices; }

    const UnlockMethod &method() const
    {
        return m_selectedMethod.id.isEmpty() ? m_methods.preferred : m_selectedMethod;
    }

    QString modelId() const { return m_modelId; }

    QString firmware() const { return m_firmware; }

    QString selectedMethod() const { return m_selectedMethod.id; }

    QString deviceName() const;

    QString methodId() const { return method().id; }

    QString methodName() const { return method().name; }

    bool nativeSetup() const { return method().tooling == "opkg"; }

    bool offlineMethod() const { return method().offline; }

    bool firmwareValid() const;

    bool compatible() const { return !methodId().isEmpty(); }

    QString otaStatus() const { return m_otaStatus; }

    bool fillerRecommended() const { return otaStatus() == "supported"; }

    bool fillerEnabled() const;
    QString fillerDetail() const;

    bool skipFiller() const;

    QString compatibilityTitle() const { return m_compatibility.title; }

    QString compatibilityDetail() const { return m_compatibility.detail; }

    QStringList selectedTools() const { return m_selectedApps.keys(); }

    QStringList selectedAppNames() const { return m_selectedApps.values(); }

    bool isToolSelected(const QString &id) const { return m_selectedApps.contains(id); }

    bool selectionReady() const;
    void catalogsReady();
    void setDevice(const QString &id, const QString &firmware);
    void setSelectedMethod(const QString &id);
    bool setToolSelected(const QString &id, bool selected);
    void reset();
  signals:
    void changed();
    void appsChanged();
    void selectedAppsChanged();
    void catalogChanged();

  private:
    void refreshMethods();
    void translateMethods();
    void catalogUpdated();
    void refreshChoices();
    QString m_modelId, m_firmware, m_otaStatus;
    UnlockCatalog::MatchingMethods m_methods;
    UnlockMethod m_selectedMethod;
    UnlockCatalog::Compatibility m_compatibility;
    QVariantList m_methodChoices;
    const Preferences &m_preferences;
    const DeviceJobs &m_jobs;
    AppCatalog &m_catalog;
    QMap<QString, QString> m_selectedApps;
    QHash<QString, QString> m_selectable;
    QString m_platform;
    QList<AppCatalog::App> m_orderedApps;
    QVariantList m_appChoices;
    QStringList m_categories;
    AgentStatus m_lastInventory;
};

#endif
