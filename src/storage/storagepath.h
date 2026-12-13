#ifndef OXYGEN_STORAGEPATH_H
#define OXYGEN_STORAGEPATH_H

#include <QDir>

namespace StoragePath
{
inline bool isRelative(const QString &path)
{
    return !path.isEmpty() && !path.contains(QChar::Null) && !path.contains('\\') &&
           !QDir::isAbsolutePath(path) && QDir::cleanPath(path) == path && path != "." &&
           path != ".." && !path.startsWith("../");
}
} // namespace StoragePath

#endif
