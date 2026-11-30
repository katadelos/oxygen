#ifndef OXYGEN_DEVICEMOUNTER_H
#define OXYGEN_DEVICEMOUNTER_H

#include "kindleusb.h"

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <memory>

// Mounts only recognized Kindle userstores through the Linux desktop service.
class DeviceMounter : public QObject
{
    Q_OBJECT
  public:
    explicit DeviceMounter(bool enabled = true, QObject *parent = nullptr);
    ~DeviceMounter() override;
    QVariantMap status(const QString &id, const QString &connection) const;
    void setEnabled(bool enabled);
    void refresh(bool retryFailed = false);
    void setInventory(const QList<UsbKindle> &devices);
    // Blocks new Mount requests for this physical connection. False means an
    // already-submitted Mount must finish before the caller may begin ejecting.
    bool hold(const QString &usbId, const QString &connectionId);

  signals:
    void changed();

  private:
    struct Private;
    std::unique_ptr<Private> m_private;
};

#endif // OXYGEN_DEVICEMOUNTER_H
