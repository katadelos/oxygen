#ifndef OXYGEN_UNLOCKCATALOG_H
#define OXYGEN_UNLOCKCATALOG_H
#include <QCoreApplication>
#include <QJsonArray>
#include <QString>
#include <QVariantList>

struct UnlockMethod {
    QString id, name, tooling, detail;
    bool offline = false;
    bool resetsDevice = false;
};

// Device compatibility and route availability are pure catalogue queries.
class UnlockCatalog
{
    Q_DECLARE_TR_FUNCTIONS(UnlockCatalog)
  public:
    struct MatchingMethods {
        QList<UnlockMethod> available;
        UnlockMethod preferred;

        UnlockMethod find(const QString &id) const;
        QVariantList choices() const;
    };

    static QJsonArray methods();
    static bool supportsModel(const QString &model);
    static bool firmwareValid(const QString &firmware);
    static QString minimumMtpFirmware(const QString &model);
    static QString mtpFirmwareError(const QString &model, const QString &firmware);
    static MatchingMethods matchingMethods(const QString &model, const QString &firmware);
    static QString otaStatus(const QString &model);

    struct Compatibility {
        QString title, detail;
    };

    static Compatibility
    compatibility(const QString &model, const QString &firmware, bool compatible);
};

#endif
