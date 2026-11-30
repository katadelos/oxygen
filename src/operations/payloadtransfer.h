#ifndef OXYGEN_PAYLOAD_TRANSFER_H
#define OXYGEN_PAYLOAD_TRANSFER_H

#include "operationstatus.h"

#include <functional>

class QFile;

namespace PayloadTransfer
{
using Acquire = std::function<void(const Payload &, QFile &, StorageJobContext &)>;
void copyPayloads(StorageAccess &storage,
                  StorageJobContext &context,
                  const QList<Payload> &payloads,
                  const Acquire &provider);
void stageFiles(StorageAccess &storage, StorageJobContext &context, const QList<StagedFile> &files);
} // namespace PayloadTransfer

#endif
