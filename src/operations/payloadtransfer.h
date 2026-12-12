#ifndef OXYGEN_PAYLOAD_TRANSFER_H
#define OXYGEN_PAYLOAD_TRANSFER_H

#include "gold/agentstatus.h"
#include "storage/storageaccess.h"

namespace PayloadTransfer
{
void stageFiles(StorageAccess &storage, StorageJobContext &context, const StagedPayload &payload);
} // namespace PayloadTransfer

#endif
