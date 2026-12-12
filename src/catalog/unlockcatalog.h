#ifndef OXYGEN_UNLOCKCATALOG_H
#define OXYGEN_UNLOCKCATALOG_H
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantList>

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
    static QJsonObject select(const Selection &selection);
    static QVariantList choices(const QString &model, const QString &firmware);
    static QString otaStatus(const QString &model);
    struct Compatibility {
        QString title, detail;
    };
    static Compatibility
    compatibility(const QString &model, const QString &firmware, bool compatible);
};

#endif
