#ifndef OXYGEN_BOOTSTRAPPLAN_H
#define OXYGEN_BOOTSTRAPPLAN_H

#include "app/selectionmodel.h"
#include "devices/devicesession.h"
#include "operationstatus.h"

// Decode declarative recipes once into the operations understood by the controller.
QList<OperationStep> bootstrapPlan(const SelectionModel &selection,
                                   StorageTransport transport,
                                   QString *error = nullptr);
QList<OperationStep> agentSetupPlan(const AgentStatus &agent,
                                   StorageTransport transport,
                                   bool skipFiller,
                                   QString *error = nullptr);

#endif // OXYGEN_BOOTSTRAPPLAN_H
