#ifndef OXYGEN_RECIPE_H
#define OXYGEN_RECIPE_H

#include <QString>

enum class StepAction : quint8 {
    Manual,
    WaitStorage,
    PrepareStorage,
    StageAgent,
    Eject,
    ConnectAgent,
    InstallApps,
    FinishSetup
};

struct OperationStage {
    enum Index : quint8 {
        Device,
        Prepare,
        Unlock,
        Setup,
        Tools,
        Done
    };

    static int indexOf(QStringView name);
    static QString id(int index);
};

struct RecipeOperation {
    QStringView name, verification;
    OperationStage::Index stage;
    StepAction action;
    bool required;
};

inline constexpr RecipeOperation recipeOperations[] = {
    {u"prepare-device", u"free-space", OperationStage::Prepare, StepAction::PrepareStorage, false},
    {u"stage-gold", u"gold-staged", OperationStage::Unlock, StepAction::StageAgent, true},
    {u"eject-device", u"disconnected", OperationStage::Unlock, StepAction::Eject, true},
    {u"verify-gold", u"gold-ready", OperationStage::Setup, StepAction::ConnectAgent, false},
    {u"install-gold-apps", u"gold-apps", OperationStage::Setup, StepAction::InstallApps, true},
    {u"finish-gold", u"gold-finished", OperationStage::Tools, StepAction::FinishSetup, true},
};

inline const RecipeOperation *recipeOperation(QStringView name)
{
    for (const auto &operation : recipeOperations) {
        if (operation.name == name) {
            return &operation;
        }
    }
    return nullptr;
}

#endif
