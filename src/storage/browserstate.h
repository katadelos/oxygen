#ifndef OXYGEN_BROWSERSTATE_H
#define OXYGEN_BROWSERSTATE_H

#include "storageaccess.h"

namespace BrowserState
{
// Runs within the caller's storage job; SQLite rolls back on failure or cancellation.
void prepare(const StorageBinding &binding,
             const QString &url,
             bool clearLog,
             StorageJobContext &context);
} // namespace BrowserState

#endif // OXYGEN_BROWSERSTATE_H
