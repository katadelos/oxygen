#ifndef OXYGEN_APPLICATION_H
#define OXYGEN_APPLICATION_H

#include "catalog/catalogdata.h"
#include "deviceentry.h"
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

enum Motion : quint8 {
    Push,
    Pop,
    SectionUp,
    SectionDown
};
Q_ENUM_NS(Motion)
} // namespace Surface

struct DeviceReadiness {
    Q_GADGET
    Q_PROPERTY(bool managing MEMBER managing)
    Q_PROPERTY(bool hasModel MEMBER hasModel)
    Q_PROPERTY(bool hasFirmware MEMBER hasFirmware)
    Q_PROPERTY(bool chooseFirmware MEMBER chooseFirmware)
    Q_PROPERTY(bool enterFirmware MEMBER enterFirmware)
    Q_PROPERTY(bool setupUnavailable MEMBER setupUnavailable)
    Q_PROPERTY(bool waiting MEMBER waiting)
    Q_PROPERTY(bool invalid MEMBER invalid)
  public:
    bool managing = false;
    bool hasModel = false, hasFirmware = false;
    bool chooseFirmware = false, enterFirmware = false;
    bool setupUnavailable = false, waiting = false, invalid = false;
};

// UI composition and navigation. All operation transitions belong to the controller.
class Application : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Surface::Id surface READ surface WRITE setSurface NOTIFY surfaceChanged)
    Q_PROPERTY(QString surfacePage READ surfacePage NOTIFY surfaceChanged)
    Q_PROPERTY(Surface::Id previousSurface READ previousSurface NOTIFY surfaceChanged)
    Q_PROPERTY(Surface::Id sidebarSection READ sidebarSection NOTIFY surfaceChanged)
    Q_PROPERTY(Surface::Motion motion READ motion NOTIFY surfaceChanged)
    Q_PROPERTY(DeviceReadiness readiness READ readiness NOTIFY changed)
    Q_PROPERTY(bool settingsLocked READ settingsLocked NOTIFY changed)
    Q_PROPERTY(Preferences *preferences READ preferences CONSTANT)
    Q_PROPERTY(CatalogData *catalogs READ catalogs CONSTANT)
    Q_PROPERTY(SelectionModel *selection READ selection NOTIFY modeChanged)
    Q_PROPERTY(DeviceSession *devices READ devices CONSTANT)
    Q_PROPERTY(OperationController *operation READ operation NOTIFY modeChanged)
    Q_PROPERTY(DeviceJobs *jobs READ jobs NOTIFY modeChanged)
    Q_PROPERTY(DeviceEntry savedDevice READ savedDevice NOTIFY pairedDeviceChanged)
    Q_PROPERTY(DeviceEntry currentDevice READ currentDevice NOTIFY devicesChanged)
    Q_PROPERTY(DeviceEntry failedDevice READ failedDevice NOTIFY devicesChanged)
    Q_PROPERTY(QList<DeviceEntry> deviceEntries READ deviceEntries NOTIFY devicesChanged)
    Q_PROPERTY(bool hasPairings READ hasPairings NOTIFY devicesChanged)
    Q_PROPERTY(bool hasPairedSetup READ hasPairedSetup NOTIFY devicesChanged)
    Q_PROPERTY(QString shortDeviceName READ shortDeviceName NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList readerChoices READ readerChoices NOTIFY devicesChanged)
    Q_PROPERTY(bool anyDeviceConnected READ anyDeviceConnected NOTIFY devicesChanged)
    Q_PROPERTY(QString wifiPeer READ wifiPeer NOTIFY surfaceChanged)
    Q_PROPERTY(bool retainedDevice READ retainedDevice NOTIFY changed)
    Q_PROPERTY(bool deviceConnected READ deviceConnected NOTIFY changed)
    Q_PROPERTY(QString connectedDeviceName READ connectedDeviceName NOTIFY devicesChanged)
    Q_PROPERTY(bool setupUnavailableForModel READ setupUnavailableForModel NOTIFY changed)
    Q_PROPERTY(bool firmwareEntryAllowed READ firmwareEntryAllowed NOTIFY changed)
    Q_PROPERTY(QString compatibilityDetail READ compatibilityDetail NOTIFY changed)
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

    Surface::Id sidebarSection() const;

    Surface::Motion motion() const { return m_motion; }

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

    DeviceEntry savedDevice() const;

    const DeviceEntry &currentDevice() const { return m_entries.current; }

    const DeviceEntry &failedDevice() const { return m_entries.failed; }

    const QList<DeviceEntry> &deviceEntries() const { return m_entries.rows; }

    bool hasPairings() const { return !jobs()->pairedDevices().isEmpty(); }

    bool hasPairedSetup() const;
    QVariantList readerChoices() const;
    bool anyDeviceConnected() const;

    Q_INVOKABLE void showPairedDevice(const QString &id);

    bool retainedDevice() const;
    bool deviceConnected() const;

    QString connectedDeviceName() const { return m_entries.connectedName; }

    QString shortDeviceName() const { return m_entries.shortName; }

    bool setupUnavailableForModel() const;
    bool firmwareEntryAllowed() const;
    QString compatibilityDetail() const;

    bool simulated() const { return m_simulated; }

    DeviceReadiness readiness() const;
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
    void refreshDevices();
    void setRoute(QList<Surface::Id> route);
    void clearSavedDevice();
    void setMockStorage(bool connected);
    bool m_simulated = false, m_developer = false;
    QList<Surface::Id> m_surfaces{Surface::Home};
    Surface::Motion m_motion = Surface::SectionDown;
    DeviceEntries m_entries;
    QString m_pairedDeviceId;
    QString m_wifiPeer;
    Preferences &m_preferences;
    CatalogData m_deviceCatalogs;
    DeviceSession m_devices;
    AppCatalog m_catalog;
    std::unique_ptr<OperationController> m_controller;
};

#endif
