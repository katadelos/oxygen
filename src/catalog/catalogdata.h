#ifndef OXYGEN_CATALOGDATA_H
#define OXYGEN_CATALOGDATA_H

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>

// Device catalogues are published together after validation and shared with discovery workers.
class CatalogData : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString error READ error NOTIFY changed FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY changed FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)

  public:
    using QObject::QObject;
    ~CatalogData() override;
    static QJsonObject document(const QString &fileName);
    static bool available();

    bool loading() const { return m_loading; }

    QString error() const { return m_error; }

    Q_INVOKABLE void refresh();

  signals:
    void ready();
    void changed();

  private:
    struct LoadResult {
        QJsonObject documents;
        QString error;
    };

    static bool validDocument(const QString &name, const QJsonObject &data);
    static QJsonObject readArchive(const QByteArray &bytes, QString &error);
    static LoadResult loadArchive(const QByteArray &bytes, QString error, const QString &cachePath);

    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QString m_error;
    bool m_loading = false;
};

#endif
