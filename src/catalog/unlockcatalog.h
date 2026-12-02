#ifndef OXYGEN_UNLOCKCATALOG_H
#define OXYGEN_UNLOCKCATALOG_H
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

// Device compatibility and route availability are pure catalogue queries.
class UnlockCatalog
{
  public:
    struct Selection {
        QString model, firmware, selected;
    };

    static QJsonArray methods();
    static bool supportsModel(const QString &model);
    static bool firmwareValid(const QString &firmware);
    static QString minimumMtpFirmware(const QString &model);
    static QString mtpFirmwareError(const QString &model, const QString &firmware);
    static bool
    matches(const QJsonObject &candidate, const QString &model, const QString &firmware);
    static QString preferred(const QString &model, const QString &firmware);
    static QJsonObject select(const Selection &selection);
    static QJsonArray choices(const QString &model, const QString &firmware);
    static QString otaStatus(const QString &model);
    static QString
    compatibilityTitle(const QString &model, const QString &firmware, bool compatible);
    static QString
    compatibilityDetail(const QString &model, const QString &firmware, bool compatible);
};

#endif
