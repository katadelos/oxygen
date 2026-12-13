#include "operationcontroller.h"

#include "app/preferences.h"
#include "catalog/catalogdata.h"
#include "gold/agentclient.h"
#include "support/diagnosticlog.h"

#include <chrono>
#include <utility>

using namespace std::chrono_literals;

OperationController::OperationController(Preferences &preferences,
                                         DeviceSession &devices,
                                         AppCatalog &catalog,
                                         bool physical,
                                         QObject *parent)
    : QObject(parent), m_preferences(preferences), m_devices(devices),
      m_jobs(physical, devices, catalog), m_selection(preferences, m_jobs, catalog)
{
    m_advanceTimer.setSingleShot(true);
    m_reconnectTimer.setInterval(2s);
    connect(&m_advanceTimer, &QTimer::timeout, this, &OperationController::next);
    const auto canDiscover = [this] {
        const auto agent = m_jobs.agentStatus();
        return m_reconnectTimer.isActive() && !m_jobs.busy() && !m_status.running() &&
               !agent.connected && (agent.prepared || !m_jobs.pairedDevices().isEmpty());
    };
    connect(&m_reconnectTimer, &QTimer::timeout, this, [this, canDiscover] {
        if (canDiscover()) {
            m_jobs.checkAgentAvailability();
        }
    });
    connect(&m_jobs, &DeviceJobs::agentAvailable, this, [this, canDiscover] {
        if (canDiscover()) {
            discoverPairedDevice();
        }
    });
    m_storageTimeout.setSingleShot(true);
    m_storageTimeout.setInterval(3min);
    connect(&m_storageTimeout, &QTimer::timeout, this, [this] {
        fail(tr("The Kindle has not reconnected after restarting. Check its screen, then reconnect "
                "the USB cable."));
    });
    connect(&m_jobs, &DeviceJobs::busyChanged, this, &OperationController::agentChanged);
    connect(&m_jobs, &DeviceJobs::agentChanged, this, &OperationController::agentChanged);
    connect(&m_jobs,
            &DeviceJobs::busyChanged,
            this,
            &OperationController::resumePairedSetup,
            Qt::QueuedConnection);
    connect(&m_jobs,
            &DeviceJobs::agentChanged,
            this,
            &OperationController::resumePairedSetup,
            Qt::QueuedConnection);
    connect(&m_devices, &DeviceSession::changed, this, &OperationController::deviceChanged);
    connect(&m_devices, &DeviceSession::changed, this, &OperationController::changed);
    connect(&m_devices, &DeviceSession::selected, this, [this](const DeviceInfo &device) {
        if (!m_reconnectTimer.isActive()) {
            m_reconnectTimer.start();
        }
        const bool replacement = !m_status.running() && !m_devices.boundIdentity().isEmpty() &&
                                 !m_devices.matchesBinding(device);
        if (replacement) {
            reset();
            m_selection.reset();
        }
        if (!m_status.started() && (device.identified() || replacement)) {
            m_selection.setDevice(device.model, device.firmware);
        }
        if (!m_jobs.busy()) {
            m_jobs.identify(device.id, device.session);
        }
    });
    connect(&m_selection, &SelectionModel::changed, this, &OperationController::changed);
    m_reconnectTimer.start();
}

OperationStatus OperationController::status() const
{
    auto result = m_status;
    auto &mismatch = result.mismatch;
    const auto *reader = m_devices.observed();
    if (mismatch.selectedModel.isEmpty()) {
        return result;
    }
    if (!reader) {
        mismatch.state = Recovery::Disconnected;
        return result;
    }
    mismatch.connectedModel = reader->model;
    mismatch.connectedFirmware = reader->firmware;
    mismatch.connectedFirmwareEntered = reader->firmwareFromSettings;
    if (!reader->identified()) {
        mismatch.state = Recovery::Identifying;
    } else if (reader->model != mismatch.selectedModel) {
        mismatch.state = Recovery::WrongModel;
    } else if (reader->firmware != mismatch.selectedFirmware) {
        mismatch.state =
            reader->firmware.isEmpty() ? Recovery::MissingFirmware : Recovery::WrongFirmware;
    } else {
        mismatch.state =
            m_devices.current().storageReady() ? Recovery::Matched : Recovery::Identifying;
    }
    return result;
}

SetupRequest OperationController::request() const
{
    return {m_selection.methodId(),
            m_selection.modelId(),
            m_selection.firmware(),
            m_selection.selectedTools(),
            m_preferences.bundleUrl()};
}

bool OperationController::canSelectApps() const
{
    return !m_status.running() && !managementBusy();
}

bool OperationController::managementBusy() const
{
    return !m_status.running() && m_jobs.busy() && !m_discovery.active;
}

bool OperationController::canStart() const
{
    const auto agent = m_jobs.agentStatus();
    if (m_selection.kindle4() && m_devices.current().model != m_selection.modelId()) {
        return false;
    }
    return canSelectApps() && !agent.setupComplete && m_selection.selectionReady();
}

bool OperationController::canInstallApps() const
{
    const auto agent = m_jobs.agentStatus();
    return canSelectApps() && agent.setupComplete && agent.verified && m_selection.selectionReady();
}

bool OperationController::start()
{
    if (!canStart()) {
        return false;
    }
    if (m_jobs.busy()) {
        stop();
    }
    m_discovery = {};
    m_management.reset();
    auto plan = bootstrapPlan(m_selection, m_devices.transport());
    if (plan.isEmpty()) {
        return false;
    }
    m_request = request();
    const auto agent = m_jobs.agentStatus();
    m_devices.bind(
        agent.verified ? agent.deviceIdentity : m_devices.selectedId(), agent.session, true);
    m_status = {};
    m_status.plan = std::move(plan);
    m_status.position = 0;
    m_status.firmwareEntered = m_devices.current().firmwareFromSettings;
    enter();
    return true;
}

void OperationController::enter()
{
    m_storageTimeout.stop();
    m_advanceTimer.stop();
    m_status.stepState = StepState::Idle;
    m_status.error.clear();
    m_status.mismatch = {};
    if (m_status.complete()) {
        agentChanged();
        return;
    }
    const auto &step = m_status.currentTask();
    const auto device = m_devices.current();
    if (step.needsStorage()) {
        if (!device.storageReady()) {
            m_status.stepState = StepState::Waiting;
            emit changed();
            return;
        }
        if (device.model != m_request.model || device.firmware != m_request.firmware) {
            m_status.mismatch = {m_request.model,
                                 m_request.firmware,
                                 m_status.firmwareEntered,
                                 device.model,
                                 device.firmware,
                                 device.firmwareFromSettings};
            fail(tr("The connected Kindle does not match the selected model and firmware."));
            return;
        }
        if (m_devices.boundIdentity().isEmpty()) {
            m_devices.bind(device.id, device.session, true);
        }
    }
    if (step.action == StepAction::FinishSetup && m_jobs.agentStatus().restoringStorage) {
        waitForStorage();
        return;
    }
    if (device.present()) {
        m_jobs.identify(device.id, device.session);
    }
    if (step.action == StepAction::Manual || step.action == StepAction::WaitStorage) {
        finishStep();
        return;
    }
    if (step.action == StepAction::Eject && !device.present()) {
        finishStep();
        return;
    }
    if (step.action == StepAction::ConnectAgent) {
        m_devices.refresh();
    }
    m_status.stepState = StepState::Running;
    m_jobs.runStep(
        step, m_request, device, [this](const StorageOutcome &outcome) { stepFinished(outcome); });
}

void OperationController::stepFinished(const StorageOutcome &outcome)
{
    if (outcome.cancelled) {
        if (m_status.stepState == StepState::Failed) {
            return;
        }
        m_status.stepState = StepState::Stopped;
        emit changed();
    } else if (!outcome.error.isEmpty()) {
        fail(outcome.error);
    } else if (m_status.currentTask().action == StepAction::Eject ||
               (m_status.currentTask().action == StepAction::FinishSetup &&
                m_jobs.agentStatus().restoringStorage)) {
        waitForStorage();
    } else {
        finishStep();
    }
}

void OperationController::waitForStorage()
{
    m_status.stepState = StepState::Waiting;
    if (m_status.currentTask().action == StepAction::FinishSetup) {
        m_storageTimeout.start();
    }
    m_devices.refresh();
    emit changed();
    deviceChanged();
}

void OperationController::finishStep()
{
    m_status.stepState = StepState::Ready;
    if (m_status.currentTask().autoAdvance) {
        m_advanceTimer.start(250ms);
    }
    emit changed();
}

void OperationController::fail(const QString &error)
{
    m_status.stepState = StepState::Failed;
    m_status.error = error;
    const auto title = m_status.currentTask().instruction.displayTitle();
    QString message = title.isEmpty() ? error : title + " — " + error;
    const auto &mismatch = m_status.mismatch;
    if (!mismatch.selectedModel.isEmpty()) {
        message +=
            QStringLiteral(" (selected model=%1 firmware=%2, connected model=%3 firmware=%4)")
                .arg(mismatch.selectedModel,
                     mismatch.selectedFirmware,
                     mismatch.connectedModel,
                     mismatch.connectedFirmware);
    }
    DiagnosticLog::instance().record("ERROR", "setup", message);
    emit changed();
}

void OperationController::agentChanged()
{
    const auto agent = m_jobs.agentStatus();
    if (m_management && m_management->phase == Management::Installed &&
        (!agent.connected || agent.session != m_management->request.session)) {
        m_management.reset();
    }
    if (agent.connected && agent.verified && !agent.deviceIdentity.isEmpty()) {
        m_devices.bind(agent.deviceIdentity, agent.session, true);
        if (!m_status.started()) {
            m_selection.setDevice(agent.model, agent.firmware);
        }
    } else if (agent.setupComplete && !agent.connected && !m_status.running() && !m_jobs.busy()) {
        m_devices.bind(agent.deviceIdentity, agent.session, false);
    }
    emit changed();
}

void OperationController::deviceChanged()
{
    const auto device = m_devices.current();
    const auto target = m_jobs.writingDevice();
    if (m_jobs.busy() && !target.isEmpty() && device.id != target) {
        stop();
        if (m_status.running()) {
            fail(tr("The selected Kindle was disconnected or replaced. Reconnect it and retry."));
        }
    }
    if (m_jobs.busy() || !m_status.running() || m_status.stepState != StepState::Waiting) {
        return;
    }
    switch (m_status.currentTask().action) {
    case StepAction::Eject:
        if (!device.present()) {
            finishStep();
        }
        return;
    case StepAction::FinishSetup: {
        const auto agent = m_jobs.agentStatus();
        if (!m_devices.pairedStorage(agent.session, agent.deviceIdentity)) {
            return;
        }
        m_storageTimeout.stop();
        m_status.stepState = StepState::Running;
        m_jobs.runAgent(&AgentClient::storageReturned,
                        [this](const StorageOutcome &outcome) { stepFinished(outcome); });
        return;
    }
    default:
        if (device.storageReady()) {
            enter();
        }
    }
}

bool OperationController::next()
{
    if (!m_status.started()) {
        return start();
    }
    if (!m_status.canAdvance()) {
        return false;
    }
    ++m_status.position;
    enter();
    return true;
}

bool OperationController::back()
{
    // Completed mutations cannot be undone by moving an instruction cursor.
    if (m_jobs.busy() || !m_status.running() || m_status.position <= 0) {
        return false;
    }
    if (m_status.plan[m_status.position - 1].action != StepAction::Manual) {
        return false;
    }
    --m_status.position;
    enter();
    return true;
}

void OperationController::retry()
{
    if (!m_jobs.busy() && m_status.canRetry()) {
        enter();
    }
}

bool OperationController::canReviewFirmware() const
{
    const auto &device = m_devices.current();
    const auto &mismatch = m_status.mismatch;
    return m_status.stage() == OperationStage::Prepare && m_status.stepState == StepState::Failed &&
           !m_jobs.busy() && device.storageReady() && mismatch.selectedModel == device.model &&
           mismatch.selectedFirmware != device.firmware &&
           (mismatch.selectedFirmwareEntered || m_devices.firmwareEntryAllowed());
}

bool OperationController::reviewFirmware()
{
    if (!canReviewFirmware()) {
        return false;
    }
    const auto device = m_devices.current();
    reset();
    m_selection.setDevice(device.model, device.firmware);
    return true;
}

void OperationController::stop()
{
    m_advanceTimer.stop();
    m_storageTimeout.stop();
    if (!m_jobs.busy() && m_status.running()) {
        m_status.stepState = StepState::Stopped;
        m_status.error.clear();
    }
    m_jobs.cancel();
    emit changed();
}

void OperationController::reset()
{
    m_advanceTimer.stop();
    m_storageTimeout.stop();
    m_jobs.reset();
    m_status = {};
    m_request = {};
    m_management.reset();
    m_discovery = {};
    m_pairingError.clear();
    m_devices.bind({}, {}, false);
    m_devices.refresh();
    emit changed();
}

void OperationController::disconnect()
{
    if (m_jobs.busy() || m_status.running()) {
        return;
    }
    m_reconnectTimer.stop();
    runManagement({ManagementRequest::Disconnect, m_jobs.agentStatus().session, {}});
}

void OperationController::uninstallApp(const QString &app)
{
    const auto agent = m_jobs.agentStatus();
    if (m_jobs.busy() || m_status.running() || !agent.setupComplete ||
        !m_selection.canRemove(app)) {
        return;
    }
    runManagement({ManagementRequest::Remove, agent.session, {app}});
}

bool OperationController::canForgetDevice() const
{
    return canSelectApps() || (m_status.canRetry() && !m_jobs.busy());
}

void OperationController::forgetDevice(const QString &id)
{
    if (id.isEmpty() || !canForgetDevice()) {
        return;
    }
    if (m_jobs.busy()) {
        m_jobs.cancel();
    }
    m_pairingError.clear();
    const bool wasPaired = m_jobs.agentStatus().paired;
    const bool forgetsInterruptedSetup = m_status.canRetry() && m_devices.boundIdentity() == id;
    m_jobs.runAgent([id](AgentClient &agent) { agent.forgetDevice(id); },
                    [this, wasPaired, forgetsInterruptedSetup](const StorageOutcome &outcome) {
                        if ((wasPaired && !m_jobs.agentStatus().paired) ||
                            (forgetsInterruptedSetup && outcome.succeeded())) {
                            reset();
                            const auto &device = m_devices.current();
                            m_selection.setDevice(device.model, device.firmware);
                            m_jobs.identify(device.id, device.session);
                        }
                        m_pairingError = outcome.error;
                        emit changed();
                    });
}

bool OperationController::setToolSelected(const QString &id, bool selected)
{
    const bool selectionChanged = m_selection.isToolSelected(id) != selected;
    if (!canSelectApps() || !m_selection.setToolSelected(id, selected)) {
        return false;
    }
    if (selectionChanged && m_management &&
        m_management->request.kind == ManagementRequest::Install) {
        m_management.reset();
        emit changed();
    }
    return true;
}

bool OperationController::installSelectedApps()
{
    if (!canInstallApps()) {
        return false;
    }
    if (m_jobs.busy()) {
        m_jobs.cancel();
    }
    runManagement(
        {ManagementRequest::Install, m_jobs.agentStatus().session, m_selection.selectedTools()});
    return true;
}

QStringList OperationController::ManagementRequest::remainingApps(const AgentStatus &agent) const
{
    if (kind == Install) {
        return agent.missingApps(apps);
    }
    if (kind == Remove && agent.inventoryKnown &&
        !agent.installedApps.contains(apps.constFirst())) {
        return {};
    }
    return apps;
}

void OperationController::ManagementRequest::run(AgentClient &client) const
{
    client.requireManagement(session);
    switch (kind) {
    case Disconnect:
        client.disconnect();
        break;
    case Install:
        client.installApps(apps);
        break;
    case Remove:
        if (!remainingApps(client.state()).isEmpty()) {
            client.removeApp(apps.constFirst());
        }
        break;
    }
}

ManagementStatus OperationController::management() const
{
    ManagementStatus status;
    const auto agent = m_jobs.agentStatus();
    if (!m_management) {
        status.busy = m_discovery.active;
        status.error = m_discovery.error;
        status.canRetry = !status.busy && !status.error.isEmpty();
        if (status.error.isEmpty()) {
            status.error = agent.error.isEmpty() ? m_jobs.downloads().error : agent.error;
        }
        return status;
    }

    const auto &[request, phase, error] = *m_management;
    status.busy = m_discovery.active || phase == Management::Running;
    status.canRetry = !m_discovery.active && phase == Management::NeedsRetry;
    status.error = error;
    if (request.kind == ManagementRequest::Install && request.session == agent.session) {
        status.submitted = true;
        status.installDone = phase == Management::Installed;
        status.reviewApps =
            phase == Management::NeedsRetry ? request.remainingApps(agent) : request.apps;
        if (phase == Management::Running) {
            status.activity = QCoreApplication::translate("Recipe", "Installing your apps");
        }
    }
    return status;
}

void OperationController::dismissInstallation()
{
    if (m_management && m_management->phase == Management::Installed) {
        m_management.reset();
        emit changed();
    }
}

void OperationController::finishManagement()
{
    if (!m_management || m_management->request.kind != ManagementRequest::Install ||
        m_management->request.session != m_jobs.agentStatus().session) {
        m_management.reset();
        return;
    }
    m_management->phase = Management::Installed;
    m_management->error.clear();
}

void OperationController::reconcileManagement(const AgentStatus &agent)
{
    if (!m_management || !agent.verified) {
        return;
    }
    const auto &request = m_management->request;
    if (request.session != agent.session) {
        m_management.reset();
    } else if (request.kind != ManagementRequest::Disconnect && agent.inventoryKnown &&
               request.remainingApps(agent).isEmpty()) {
        finishManagement();
    }
}

void OperationController::discoverPairedDevice()
{
    m_discovery.active = true;
    m_jobs.runAgent(&AgentClient::connectPaired, [this](const StorageOutcome &outcome) {
        const auto agent = m_jobs.agentStatus();
        if (agent.verified && outcome.succeeded()) {
            DiagnosticLog::instance().record(
                "INFO", "connection", QString("Paired %1 connected over SSH").arg(agent.model));
            reconcileManagement(agent);
        } else if (!outcome.error.isEmpty() && outcome.error != m_discovery.error) {
            DiagnosticLog::instance().record("ERROR", "connection", outcome.error);
        }
        m_discovery = {false, outcome.error};
        m_reconnectTimer.setInterval(outcome.error.isEmpty() ? 2s : 10s);
        emit changed();
    });
}

void OperationController::runManagement(ManagementRequest request)
{
    m_discovery = {};
    m_management = Management{request, Management::Running, {}};
    m_jobs.runAgent([request](AgentClient &client) { request.run(client); },
                    [this](const StorageOutcome &outcome) {
                        if (outcome.succeeded()) {
                            finishManagement();
                        } else {
                            m_management->phase = Management::NeedsRetry;
                            m_management->error = outcome.error;
                            reconcileManagement(m_jobs.agentStatus());
                            if (!outcome.error.isEmpty()) {
                                DiagnosticLog::instance().record(
                                    "ERROR", "management", outcome.error);
                            }
                        }
                        emit changed();
                    });
}

bool OperationController::runFiller(Filler::Action action)
{
    const auto device = m_devices.current();
    if (m_status.running() || !device.storageReady()) {
        return false;
    }
    if (action == Filler::Action::None) {
        const auto previous = m_jobs.fillerStatus().action;
        action = Filler::writesStorage(previous) ? previous : Filler::Action::Inspect;
    }
    if (action == Filler::Action::Create &&
        (!m_selection.fillerEnabled() || m_devices.identityPending())) {
        return false;
    }
    return m_jobs.filler(action, device);
}

bool OperationController::preview(int stage, int index)
{
    if (!m_jobs.simulated()) {
        return false;
    }
    reset();
    m_request = request();
    m_status.firmwareEntered = m_devices.current().firmwareFromSettings;
    m_status.plan = bootstrapPlan(m_selection, m_devices.transport());
    if (stage == OperationStage::Done) {
        m_status.position = m_status.plan.size();
        emit changed();
        return true;
    }
    int found = 0;
    for (int i = 0; i < m_status.plan.size(); ++i) {
        if (m_status.plan[i].stage == stage && found++ == index) {
            m_status.position = i;
            m_status.stepState = StepState::Ready;
            emit changed();
            return true;
        }
    }
    return stage == OperationStage::Device;
}

void OperationController::resumePairedSetup()
{
    const auto agent = m_jobs.agentStatus();
    if (!CatalogData::available() || m_jobs.busy() || m_status.running() || !agent.verified ||
        agent.setupComplete) {
        return;
    }
    m_request = {{}, agent.model, agent.firmware, agent.requestedApps, m_preferences.bundleUrl()};
    auto plan = agentSetupPlan(agent, m_devices.transport(), m_preferences.skipFiller());
    m_status = {};
    m_status.plan = std::move(plan);
    m_status.position = 0;
    enter();
}

void OperationController::catalogsReady()
{
    m_jobs.refreshPairedDevices();
    m_selection.catalogsReady();
    resumePairedSetup();
}

void OperationController::retryManagement()
{
    if (m_jobs.busy() || m_status.running()) {
        return;
    }
    if (m_management) {
        if (m_management->phase == Management::NeedsRetry) {
            runManagement(m_management->request);
        }
        return;
    }
    if (!m_reconnectTimer.isActive()) {
        m_reconnectTimer.start();
    }
    discoverPairedDevice();
}
