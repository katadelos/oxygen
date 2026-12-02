#ifndef OXYGEN_KINDLEDETECTOR_H
#define OXYGEN_KINDLEDETECTOR_H

#include "kindleusb.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>

class QThread;

// Reads mounted Kindle userstores; it never mounts, modifies or ejects a device.
class KindleDetector : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)

  public:
    explicit KindleDetector(bool scanMountedVolumes = true, QObject *parent = nullptr);
    ~KindleDetector() override;
    QVariantList devices() const;
    static QVariantMap inspectRoot(const QString &root, const QString &name, bool fixture);

    void setScanMountedVolumes(bool enabled);
    void setFixtureRoot(const QString &root);

    void refresh();

  signals:
    void changed();
    void scanned(const QList<UsbKindle> &inventory);

  private:
    void invalidateScan();
    bool m_scanMountedVolumes;
    quint64 m_generation = 0;
    QPointer<QThread> m_scanThread;
    QString m_fixtureRoot;
    QVariantList m_devices;
    QTimer m_timer;
};

#endif // OXYGEN_KINDLEDETECTOR_H
