#ifndef OXYGEN_DEVICEEJECTOR_H
#define OXYGEN_DEVICEEJECTOR_H

#include <QByteArray>
#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>

// Submits a non-forced native eject for one verified mounted device.
class DeviceEjector : public QObject
{
    Q_OBJECT
  public:
    explicit DeviceEjector(QObject *parent = nullptr);
    ~DeviceEjector() override;
    using Completion = std::function<void(const QString &)>;
    void eject(const QString &root, const QByteArray &expectedDevice, Completion done);
    // Invalidates callbacks; an OS unmount already submitted cannot be withdrawn.
    void cancel();

  private:
    struct Operation;
    void complete(quint64 generation, const QString &error);
    quint64 m_generation = 0;
    Completion m_done;
    std::shared_ptr<std::atomic_bool> m_cancelled;
};

#endif // OXYGEN_DEVICEEJECTOR_H
