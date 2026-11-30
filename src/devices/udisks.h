#ifndef OXYGEN_UDISKS_H
#define OXYGEN_UDISKS_H

#include <QDBusConnection>
#include <QDBusMessage>
#include <QVariantMap>

namespace UDisks
{
inline constexpr QLatin1StringView service("org.freedesktop.UDisks2");
inline constexpr QLatin1StringView blockInterface("org.freedesktop.UDisks2.Block");
inline constexpr QLatin1StringView filesystemInterface("org.freedesktop.UDisks2.Filesystem");
inline constexpr QLatin1StringView blockObjectPrefix("/org/freedesktop/UDisks2/block_devices/");
inline constexpr int interactiveTimeoutMs = 120 * 1000;

inline QDBusMessage
resolveDevice(const QDBusConnection &bus, const QByteArray &device, int timeoutMs)
{
    auto request = QDBusMessage::createMethodCall(service,
                                                  "/org/freedesktop/UDisks2/Manager",
                                                  "org.freedesktop.UDisks2.Manager",
                                                  "ResolveDevice");
    request << QVariantMap{{"path", QString::fromLocal8Bit(device)}} << QVariantMap{};
    return bus.call(request, QDBus::Block, timeoutMs);
}

inline QDBusMessage properties(const QDBusConnection &bus,
                               const QString &object,
                               QLatin1StringView interface,
                               int timeoutMs)
{
    auto request = QDBusMessage::createMethodCall(
        service, object, "org.freedesktop.DBus.Properties", "GetAll");
    request << QString(interface);
    return bus.call(request, QDBus::Block, timeoutMs);
}
} // namespace UDisks

#endif // OXYGEN_UDISKS_H
