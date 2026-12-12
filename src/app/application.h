#ifndef OXYGEN_APPLICATION_H
#define OXYGEN_APPLICATION_H

#include "catalog/catalogdata.h"
#include "operations/operationcontroller.h"
#include "preferences.h"
#include "selectionmodel.h"
#include "support/diagnosticlog.h"

#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>

namespace Surface
{
Q_NAMESPACE
QML_NAMED_ELEMENT(Surface)

enum Id : quint8 {
    Home,
    Details,
    Wizard,
    Filler,
    Developer,
    Credits,
    Settings,
    Logs,
    Device,
    Devices,
    PairedDevice,
    Shell,
    Wifi
};
Q_ENUM_NS(Id)
} // namespace Surface

// UI composition and navigation. All operation transitions belong to the controller.
class Application : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Surface::Id surface READ surface WRITE setSurface NOTIFY surfaceChanged)
    Q_PROPERTY(QString surfacePage READ surfacePage NOTIFY surfaceChanged)
    Q_PROPERTY(Surface::Id backSurface READ backSurface NOTIFY surfaceChanged)
    Q_PROPERTY(Surface::Id previousSurface READ previousSurface NOTIFY surfaceChanged)
    Q_PROPERTY(Surface::Id sidebarSection READ sidebarSection NOTIFY surfaceChanged)
    Q_PROPERTY(qsizetype navigationDepth READ navigationDepth NOTIFY surfaceChanged)
    Q_PROPERTY(bool settingsLocked READ settingsLocked NOTIFY changed)
    Q_PROPERTY(Preferences *preferences READ preferences CONSTANT)
    Q_PROPERTY(CatalogData *catalogs READ catalogs CONSTANT)
    Q_PROPERTY(SelectionModel *selection READ selection NOTIFY modeChanged)
    Q_PROPERTY(DeviceSession *devices READ devices CONSTANT)
    Q_PROPERTY(OperationController *operation READ operation NOTIFY modeChanged)
    Q_PROPERTY(DeviceJobs *jobs READ jobs NOTIFY modeChanged)
    Q_PROPERTY(QVariantMap pairedDevice READ pairedDevice NOTIFY pairedDeviceChanged)
    Q_PROPERTY(QVariantList deviceEntries READ deviceEntries NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList readerChoices READ readerChoices NOTIFY devicesChanged)
    Q_PROPERTY(bool anyDeviceConnected READ anyDeviceConnected NOTIFY devicesChanged)
    Q_PROPERTY(QString wifiPeer READ wifiPeer NOTIFY surfaceChanged)
    Q_PROPERTY(bool retainedDevice READ retainedDevice NOTIFY changed)
    Q_PROPERTY(bool deviceConnected READ deviceConnected NOTIFY changed)
    Q_PROPERTY(QString connectedDeviceName READ connectedDeviceName NOTIFY changed)
    Q_PROPERTY(bool setupUnavailableForModel READ setupUnavailableForModel NOTIFY changed)
    Q_PROPERTY(bool firmwareEntryAllowed READ firmwareEntryAllowed NOTIFY changed)
    Q_PROPERTY(QString compatibilityDetail READ compatibilityDetail NOTIFY changed)
    Q_PROPERTY(QString connectionChannel READ connectionChannel NOTIFY changed)
    Q_PROPERTY(QVariantList previewMethods READ previewMethods NOTIFY catalogsReady)
    Q_PROPERTY(bool developerMode READ developerMode NOTIFY modeChanged)
    Q_PROPERTY(bool simulated READ simulated CONSTANT)
    Q_PROPERTY(DiagnosticLog *logs READ logs CONSTANT)
  public:
    Application(bool simulated, Preferences &preferences, QObject *parent = nullptr);
    ~Application() override;

    Surface::Id surface() const { return m_surfaces.last(); }

    QString surfaceId() const;

    QString surfacePage() const;

    Surface::Id backSurface() const { return previousSurface(); }

    Surface::Id sidebarSection() const;
    qsizetype navigationDepth() const { return m_surfaces.size(); }

    QString wifiPeer() const { return m_wifiPeer; }

    Surface::Id previousSurface() const
    {
        return m_surfaces.value(m_surfaces.size() - 2, Surface::Home);
    }

    void setSurface(Surface::Id destination);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void openSurface(const QString &id);

    Preferences *preferences() { return &m_preferences; }

    CatalogData *catalogs() { return &m_deviceCatalogs; }

    SelectionModel *selection() const { return m_controller->selection(); }

    DeviceSession *devices() { return &m_devices; }

    OperationController *operation() const { return m_controller.get(); }

    DeviceJobs *jobs() const { return &m_controller->jobs(); }

    QVariantMap pairedDevice() const;
    QVariantList deviceEntries() const;
    QVariantList readerChoices() const;
    bool anyDeviceConnected() const;

    Q_INVOKABLE void showPairedDevice(const QString &id);

    bool retainedDevice() const;
    bool deviceConnected() const;
    QString connectedDeviceName() const;
    bool setupUnavailableForModel() const;
    bool firmwareEntryAllowed() const;
    QString compatibilityDetail() const;
    QString connectionChannel() const;

    bool simulated() const { return m_simulated; }

    bool settingsLocked() const;

    bool developerMode() const { return m_developer; }

    Q_INVOKABLE void setSkipFiller(bool skip);
    Q_INVOKABLE bool setBundleUrl(const QString &address);
    Q_INVOKABLE void setSelectedMethod(const QString &id);
    Q_INVOKABLE bool setPreviewMethod(const QString &method);
    static QVariantList previewMethods();

    static DiagnosticLog *logs() { return &DiagnosticLog::instance(); }

    Q_INVOKABLE bool startUnlock();
    Q_INVOKABLE void setDevice(const QString &model, const QString &firmware);
    Q_INVOKABLE void setDeveloperMode(bool enabled);
    Q_INVOKABLE void setMockConnected(bool connected);

  signals:
    void changed();
    void modeChanged();
    void surfaceChanged();
    void pairedDeviceChanged();
    void devicesChanged();
    void catalogsReady();

  private:
    bool physical() const { return !m_simulated && !m_developer; }

    void createController();
    void setMockStorage(bool connected);
    bool m_simulated = false, m_developer = false;
    QList<Surface::Id> m_surfaces{Surface::Home};
    QString m_pairedDeviceId;
    QString m_wifiPeer;
    Preferences &m_preferences;
    CatalogData m_deviceCatalogs;
    DeviceSession m_devices;
    AppCatalog m_catalog;
    std::unique_ptr<OperationController> m_controller;
};

#endif
