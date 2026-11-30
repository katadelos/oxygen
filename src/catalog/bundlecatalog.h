#ifndef OXYGEN_BUNDLECATALOG_H
#define OXYGEN_BUNDLECATALOG_H

#include <QJsonObject>
#include <QString>

namespace BundleCatalog
{
QJsonObject load(const QString &directory);
bool valid(const QJsonObject &catalog);
QJsonObject match(const QJsonObject &catalog,
                  const QString &method,
                  const QString &model,
                  const QString &firmware,
                  QString &error);
} // namespace BundleCatalog

#endif
