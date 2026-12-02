#ifndef OXYGEN_CATALOGDATA_H
#define OXYGEN_CATALOGDATA_H

#include <QJsonObject>
#include <QNetworkAccessManager>

// Load before constructing catalog consumers. A successful snapshot is immutable.
class CatalogData : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

  public:
    using QObject::QObject;
    static QJsonObject document(const QString &fileName);
    QString error() const { return m_error; }
    Q_INVOKABLE void refresh();

  signals:
    void ready();
    void errorChanged();

  private:
    QNetworkAccessManager m_network;
    QString m_error;
    bool m_loading = false;
};

#endif
