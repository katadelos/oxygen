#ifndef OXYGEN_OPERATIONSTATUS_H
#define OXYGEN_OPERATIONSTATUS_H

#include "gold/agentstatus.h"
#include "storage/storageaccess.h"

#include <QCoreApplication>

#include <QtQmlIntegration/qqmlintegration.h>
#include <algorithm>

enum class StepState : quint8 {
    Idle,
    Waiting,
    Running,
    Ready,
    Failed,
    Stopped
};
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

struct Instruction {
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString title READ displayTitle)
    Q_PROPERTY(QString body READ displayBody)
    Q_PROPERTY(QString help READ displayHelp)
    Q_PROPERTY(QString buttonLabel READ displayButtonLabel)
    Q_PROPERTY(QString actionLabel READ displayActionLabel)
    Q_PROPERTY(QString deviceText MEMBER deviceText)
    Q_PROPERTY(QString actionSurface MEMBER actionSurface)
  public:
    QString id, title, body, help, buttonLabel, deviceText;
    QString actionLabel, actionSurface;
    QString translationContext = QStringLiteral("Recipe");

    QString localize(const QString &source) const
    {
        return source.isEmpty()
                   ? QString()
                   : QCoreApplication::translate(translationContext.toUtf8().constData(),
                                                 source.toUtf8().constData());
    }

    QString displayTitle() const { return localize(title); }

    QString displayBody() const { return localize(body); }

    QString displayHelp() const { return localize(help); }

    QString displayButtonLabel() const { return localize(buttonLabel); }

    QString displayActionLabel() const { return localize(actionLabel); }
};

struct OperationStep {
    Q_GADGET
    Q_PROPERTY(int stage MEMBER stage)
    Q_PROPERTY(Instruction instruction READ displayInstruction)
    Q_PROPERTY(bool requiresOperation READ requiresOperation)
    Q_PROPERTY(bool autoAdvance MEMBER autoAdvance)
    Q_PROPERTY(bool uploading READ uploading)
  public:
    int stage = 0;
    Instruction instruction;
    StepAction action = StepAction::Manual;
    bool autoAdvance = false;
    QString browserUrl;
    bool clearBrowserLog = false;

    Instruction displayInstruction() const { return instruction; }

    bool requiresOperation() const { return action != StepAction::Manual; }

    bool needsStorage() const
    {
        return uploading() || action == StepAction::PrepareStorage ||
               action == StepAction::WaitStorage;
    }

    bool uploading() const { return action == StepAction::StageAgent; }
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

struct DeviceMismatch {
    Q_GADGET
    Q_PROPERTY(QString selectedModel MEMBER selectedModel)
    Q_PROPERTY(QString selectedFirmware MEMBER selectedFirmware)
    Q_PROPERTY(bool selectedFirmwareEntered MEMBER selectedFirmwareEntered)
    Q_PROPERTY(QString connectedModel MEMBER connectedModel)
    Q_PROPERTY(QString connectedFirmware MEMBER connectedFirmware)
    Q_PROPERTY(bool connectedFirmwareEntered MEMBER connectedFirmwareEntered)
    Q_PROPERTY(bool observed MEMBER observed)
    Q_PROPERTY(bool matches MEMBER matches)
    Q_PROPERTY(bool identifying MEMBER identifying)
  public:
    QString selectedModel, selectedFirmware;
    bool selectedFirmwareEntered = false;
    QString connectedModel, connectedFirmware;
    bool connectedFirmwareEntered = false;
    bool observed = false, matches = false, identifying = false;
};

struct OperationStatus {
    Q_GADGET
    Q_PROPERTY(int stage READ stage)
    Q_PROPERTY(int substep READ substep)
    Q_PROPERTY(int taskCount READ taskCount)
    Q_PROPERTY(QString error MEMBER error)
    Q_PROPERTY(QStringList stages READ stages)
    Q_PROPERTY(QStringList taskChoices READ taskChoices)
    Q_PROPERTY(bool canAdvance READ canAdvance)
    Q_PROPERTY(OperationStep task READ currentTask)
    Q_PROPERTY(QString summary READ displaySummary)
    Q_PROPERTY(bool running READ running)
    Q_PROPERTY(bool started READ started)
    Q_PROPERTY(bool complete READ complete)
    Q_PROPERTY(bool atDeviceStage READ atDeviceStage)
    Q_PROPERTY(bool busy READ busy)
    Q_PROPERTY(bool waiting READ waiting)
    Q_PROPERTY(bool canRetry READ canRetry)
    Q_PROPERTY(bool canStop READ canStop)
    Q_PROPERTY(DeviceMismatch mismatch READ deviceMismatch)
  public:
    QList<OperationStep> plan;
    // Before the first instruction is configuration. One past the last is completion.
    qsizetype position = -1;
    StepState stepState = StepState::Idle;
    QString error;
    DeviceMismatch mismatch;
    bool firmwareEntered = false;

    const DeviceMismatch &deviceMismatch() const { return mismatch; }

    bool started() const { return position >= 0; }

    bool running() const { return started() && position < plan.size(); }

    bool complete() const { return position == plan.size(); }

    const OperationStep &currentTask() const
    {
        static const OperationStep empty;
        return running() ? plan.at(position) : empty;
    }

    int stage() const { return complete() ? OperationStage::Done : currentTask().stage; }

    bool atDeviceStage() const { return stage() == OperationStage::Device; }

    int substep() const { return countStageSteps(position); }

    int taskCount() const { return countStageSteps(plan.size()); }

    static QStringList stages();

    QStringList taskChoices() const
    {
        QStringList titles;
        const int current = stage();
        for (const auto &step : plan) {
            if (step.stage == current) {
                titles.append(step.instruction.displayTitle());
            }
        }
        return titles;
    }

    QString displaySummary() const
    {
        if (stepState == StepState::Waiting) {
            switch (currentTask().action) {
            case StepAction::Eject:
                return QCoreApplication::translate("OperationController",
                                                   "It is safe to unplug your Kindle.");
            case StepAction::FinishSetup:
                return QCoreApplication::translate("OperationController",
                                                   "Waiting for your Kindle’s storage to return…");
            default:
                return QCoreApplication::translate(
                    "OperationController", "Connect your Kindle and make its storage available.");
            }
        }
        if (stepState == StepState::Stopped) {
            return QCoreApplication::translate("OperationController",
                                               "Stopped. Retry when you are ready.");
        }
        return busy() ? currentTask().instruction.displayBody() : error;
    }

    bool busy() const { return stepState == StepState::Running; }

    bool waiting() const { return stepState == StepState::Waiting; }

    bool canAdvance() const { return stepState == StepState::Ready; }

    bool canRetry() const
    {
        return running() && (stepState == StepState::Failed || stepState == StepState::Stopped);
    }

    bool canStop() const { return running() && (busy() || waiting()); }

  private:
    int countStageSteps(qsizetype end) const
    {
        if (!running()) {
            return 0;
        }
        const int current = stage();
        return std::count_if(
            plan.cbegin(), plan.cbegin() + end, [current](const OperationStep &step) {
                return step.stage == current;
            });
    }
};

struct ManagementStatus {
    Q_GADGET
    Q_PROPERTY(QString error MEMBER error)
    Q_PROPERTY(QString activity READ activity)
    Q_PROPERTY(QStringList reviewApps MEMBER reviewApps)
    Q_PROPERTY(bool installDone READ installDone)
    Q_PROPERTY(bool busy READ busy)
    Q_PROPERTY(bool canRetry READ canRetry)
  public:
    enum class Phase : quint8 {
        Idle,
        Discovering,
        Running,
        NeedsRetry,
        Installed
    };
    Phase phase = Phase::Idle;
    QString error;
    QStringList reviewApps;

    bool installDone() const { return phase == Phase::Installed; }

    QString activity() const
    {
        if (phase == Phase::Running && !reviewApps.isEmpty()) {
            return QCoreApplication::translate("Recipe", "Installing your apps");
        }
        return {};
    }

    bool busy() const { return phase == Phase::Discovering || phase == Phase::Running; }

    bool canRetry() const { return phase == Phase::NeedsRetry; }
};

namespace Filler
{
Q_NAMESPACE
QML_NAMED_ELEMENT(Filler)

enum class Action : quint8 {
    None,
    Inspect,
    Create,
    Remove
};
Q_ENUM_NS(Action)

constexpr bool writesStorage(Action action)
{
    return action == Action::Create || action == Action::Remove;
}
} // namespace Filler

struct FillerSpace {
    Q_GADGET
    Q_PROPERTY(bool available MEMBER available)
    Q_PROPERTY(qint64 freeBytes MEMBER freeBytes)
    Q_PROPERTY(qint64 ownedBytes MEMBER ownedBytes)
  public:
    bool available = false;
    qint64 freeBytes = -1, ownedBytes = 0;
};

struct FillerStatus {
    Q_GADGET
    Q_PROPERTY(bool available READ available)
    Q_PROPERTY(bool canFill READ canFill)
    Q_PROPERTY(bool managed READ managed)
    Q_PROPERTY(bool busy READ busy)
    Q_PROPERTY(bool cancelling READ cancelling)
    Q_PROPERTY(bool cancelled READ cancelled)
    Q_PROPERTY(bool finished READ finished)
    Q_PROPERTY(qint64 freeBytes READ freeBytes)
    Q_PROPERTY(qint64 ownedBytes READ ownedBytes)
    Q_PROPERTY(QString error MEMBER error)
    Q_PROPERTY(QString summary MEMBER summary)
    Q_PROPERTY(Filler::Action action MEMBER action)
  public:
    using Action = Filler::Action;
    enum class Phase : quint8 {
        Idle,
        Running,
        Stopping,
        Stopped,
        Finished
    };

    static constexpr qint64 targetFreeBytes = 70LL * 1000 * 1000;

    FillerSpace space;

    bool available() const { return space.available; }
    qint64 freeBytes() const { return space.freeBytes; }
    qint64 ownedBytes() const { return space.ownedBytes; }
    bool canFill() const { return space.freeBytes > targetFreeBytes; }

    Action action = Action::None;
    Phase phase = Phase::Idle;
    QString error, summary;

    bool managed() const { return space.ownedBytes > 0; }

    bool busy() const { return phase == Phase::Running || phase == Phase::Stopping; }

    bool cancelling() const { return phase == Phase::Stopping; }

    bool cancelled() const { return phase == Phase::Stopped; }

    bool finished() const { return phase == Phase::Finished; }
};

#endif // OXYGEN_OPERATIONSTATUS_H
