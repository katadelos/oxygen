#ifndef OXYGEN_BOOTSTRAPPLAN_H
#define OXYGEN_BOOTSTRAPPLAN_H

#include "app/selectionmodel.h"
#include "devices/devicesession.h"
#include "operationstatus.h"

// Build the wizard from the selected method's recipe and shared setup recipes.
QList<OperationStep> bootstrapPlan(const SelectionModel &selection,
                                   StorageTransport transport,
                                   QString *error = nullptr);
QList<OperationStep> agentSetupPlan(const AgentStatus &agent,
                                   StorageTransport transport,
                                   bool skipFiller,
                                   QString *error = nullptr);

#endif // OXYGEN_BOOTSTRAPPLAN_H
