#ifndef OXYGEN_FILLERSTORAGE_H
#define OXYGEN_FILLERSTORAGE_H

#include "operationstatus.h"

namespace FillerStorage
{
inline constexpr QLatin1StringView manifestPath("oxygen-filler/manifest.json");
inline constexpr char manifestContents[] = R"({"owner":"Oxygen"})";
QString filePath(int number);
FillerSpace run(FillerStatus::Action action, StorageAccess &storage, StorageJobContext &context);
} // namespace FillerStorage

#endif // OXYGEN_FILLERSTORAGE_H
