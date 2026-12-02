#ifndef OXYGEN_WIFINETWORKS_H
#define OXYGEN_WIFINETWORKS_H

#include <QByteArray>
#include <QCoreApplication>
#include <QVariantMap>

class AgentTransport;

class WifiNetworks
{
    Q_DECLARE_TR_FUNCTIONS(WifiNetworks)
  public:
    static QString
    validationError(const QString &ssid, const QString &security, const QString &password);
    static QVariantMap read(AgentTransport &transport, bool scan);
    static QVariantMap add(AgentTransport &transport,
                           const QString &ssid,
                           const QString &security,
                           const QString &password);
};
#endif
