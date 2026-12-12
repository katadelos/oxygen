#include "devicejobs.h"

#include "catalog/appcatalog.h"
#include "development/simulateddevice.h"
#include "devices/deviceejector.h"
#include "devices/wifinetworks.h"
#include "fillerstorage.h"
#include "gold/artifactservice.h"
#include "payloadtransfer.h"
#include "storage/browserstate.h"
#include "storage/filesystemaccess.h"
#include "support/httpserver.h"

#include <QFileInfo>
#include <QSemaphore>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <optional>
#include <utility>

struct DeviceJobs::Private {
    static constexpr int idlePollMilliseconds = 250;
    DeviceJobs *owner;
    DeviceSession &devices;
    const AppCatalog &catalog;
    bool physical, shuttingDown = false;
    struct ActiveJob {
        QString target;
        Completion done;
    };
    std::optional<ActiveJob> active;
    ArtifactService artifacts;
    DeviceEjector ejector;
    QObject *worker;
    QTimer *poller = nullptr;
    std::weak_ptr<ShellChannel> shellChannel;
    QTemporaryDir temporary;
    QString dataRoot;
    std::unique_ptr<AgentClient> agent;
    SimulatedDevice *simulation = nullptr;
    QString simulationError;
    // Also identifies queued status updates and idle discovery after the job finishes.
    std::shared_ptr<std::atomic_bool> cancellation = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> jobCancellation = cancellation;
    AgentStatus agentState;
    QVariantList pairedDevices;
    DownloadStatus downloadState;
    StorageProgress progressState;
    FillerStatus fillerState;

    Private(DeviceJobs *parent, DeviceSession &session, const AppCatalog &store, bool real)
        : owner(parent), devices(session), catalog(store), physical(real),
          worker(session.mtp().executor()),
          dataRoot(real ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                        : QFileInfo(temporary.path()).canonicalFilePath())
    {
        artifacts.progress = [this](const QString &message) {
            downloadState.summary = message;
            progressState = {0, 0, message};
            emit owner->changed();
        };
    }

    ~Private()
    {
        shuttingDown = true;
        cancellation->store(true);
        devices.mtp().cancel();
        ejector.cancel();
        artifacts.stop();
        QMetaObject::invokeMethod(
            worker,
            [this] {
                delete poller;
                agent.reset();
            },
            Qt::BlockingQueuedConnection);
        devices.mtp().pauseDiscovery(false);
    }

    template <class T, class Start> T awaitMain(Start start)
    {
        struct Reply {
            QSemaphore ready;
            T value{};
            QString error;
        };

        auto reply = std::make_shared<Reply>();
        auto token = jobCancellation;
        QMetaObject::invokeMethod(owner, [start = std::move(start), reply, token]() mutable {
            if (token->load()) {
                reply->ready.release();
                return;
            }
            try {
                start([reply](T value, QString error = {}) {
                    reply->value = std::move(value);
                    reply->error = std::move(error);
                    reply->ready.release();
                });
            } catch (const StorageFailure &failure) {
                reply->error = failure.message;
                reply->ready.release();
            }
        });
        while (!reply->ready.tryAcquire(1, 20)) {
            if (token->load()) {
                throw StorageCancelled{};
            }
        }
        if (token->load()) {
            throw StorageCancelled{};
        }
        if (!reply->error.isEmpty()) {
            throw StorageFailure{reply->error};
        }
        return std::move(reply->value);
    }

    template <class Call> void main(Call call)
    {
        awaitMain<bool>([call = std::move(call)](const auto &done) {
            call();
            done(true);
        });
    }

    quint16 listen()
    {
        return awaitMain<quint16>([](const auto &done) {
            auto &server = HttpServer::instance();
            QString error;
            if (!server.listen(0, &error)) {
                throw StorageFailure{error};
            }
            done(server.port());
        });
    }

    void publishPairedDevices()
    {
        const auto list = agent->pairedDevices();
        QMetaObject::invokeMethod(owner, [this, list] {
            if (pairedDevices != list) {
                pairedDevices = list;
                emit owner->pairedDevicesChanged();
            }
        });
    }

    AgentServices agentServices()
    {
        AgentServices services;
        services.dataRoot = dataRoot;
        services.pairingsChanged = [this] { publishPairedDevices(); };
        services.listen = [this] {
            return listen();
        };
        services.fetchBundleFile = [this](const QString &url, const QString &path, qint64 limit) {
            awaitMain<bool>([this, url, path, limit](const auto &done) {
                artifacts.fetch(
                    url,
                    path,
                    [done](QString error) { done(true, std::move(error)); },
                    true,
                    limit);
            });
        };
        services.prepareApps = [this](const QStringList &apps,
                                      const QString &platform,
                                      const QString &upstream,
                                      const QString &directory,
                                      const QStringList &sdkPackages) {
            if (simulation) {
                QStringList names;
                if (!PreparedApps::readerOnly(apps, sdkPackages)) {
                    names = awaitMain<QStringList>([this, platform](const auto &done) {
                        done(catalog.packageNames(platform));
                    });
                }
                return simulation->prepareApps(apps, platform, directory, sdkPackages, names);
            }
            return awaitMain<PreparedApps>(
                [this, apps, platform, upstream, directory, sdkPackages](auto done) {
                    artifacts.prepare(
                        apps, platform, upstream, directory, sdkPackages, std::move(done));
                });
        };
        services.servePackages = [this](const QString &session) {
            if (simulation) {
                return;
            }
            main([this, session] {
                const auto error = artifacts.servePackages(session);
                if (!error.isEmpty()) {
                    throw StorageFailure{error};
                }
            });
        };
        services.stopServing = [this] {
            QMetaObject::invokeMethod(owner, [this] { artifacts.stopServing(); });
        };
        return services;
    }

    void publishAgentStatus(const AgentStatus &state, const DownloadStatus &downloads)
    {
        if (state.connected && !poller->isActive()) {
            poller->start();
        } else if (!state.connected && poller->isActive()) {
            poller->stop();
        }
        QMetaObject::invokeMethod(owner, [this, state, downloads, token = jobCancellation] {
            if (token != cancellation) {
                return;
            }
            const bool wasBusy = owner->busy();
            agentState = state;
            if (owner->busy() != wasBusy) {
                emit owner->busyChanged();
            }
            if (downloadState.busy && !downloads.busy) {
                progressState = {};
            }
            downloadState = downloads;
            emit owner->agentChanged();
            emit owner->changed();
        });
    }

    void configurePolling()
    {
        poller = new QTimer(worker);
        poller->setInterval(idlePollMilliseconds);
        QObject::connect(poller, &QTimer::timeout, worker, [this] {
            if (poller->interval() != idlePollMilliseconds) {
                const auto channel = shellChannel.lock();
                if (!channel || channel->stopped) {
                    poller->setInterval(idlePollMilliseconds);
                }
            }
            if (jobCancellation->load()) {
                return;
            }
            try {
                agent->poll();
            } catch (const StorageCancelled &) {
                agent->cancel();
            } catch (const StorageFailure &) {
                agent->cancel();
            }
        });
    }

    void initialize()
    {
        std::unique_ptr<AgentTransport> transport;
        if (physical) {
            transport = std::make_unique<SshConnection>(jobCancellation);
        } else {
            try {
                auto simulated = std::make_unique<SimulatedDevice>(dataRoot);
                simulation = simulated.get();
                transport = std::move(simulated);
            } catch (const StorageFailure &failure) {
                simulationError = failure.message;
                return;
            }
        }
        configurePolling();
        agent = std::make_unique<AgentClient>(
            std::move(transport),
            agentServices(),
            [this](const AgentStatus &state, const DownloadStatus &downloads) {
                publishAgentStatus(state, downloads);
            });
        publishPairedDevices();
    }

    void releaseJob()
    {
        active.reset();
        devices.mtp().pauseDiscovery(false);
    }

    void complete(const StorageOutcome &outcome, const std::shared_ptr<std::atomic_bool> &token)
    {
        if (token != cancellation) {
            return;
        }
        if (active) {
            auto done = std::move(active->done);
            releaseJob();
            if (done) {
                done(outcome);
            }
        }
        emit owner->busyChanged();
        emit owner->changed();
    }

    bool canStart(const Completion &done) const
    {
        if (!owner->busy() && !shuttingDown) {
            return true;
        }
        if (done) {
            done({QCoreApplication::translate("OperationController",
                                              "Wait for the previous operation to stop."),
                  false});
        }
        return false;
    }

    void start(const QString &target, std::function<void()> work, Completion done)
    {
        active = ActiveJob{target, std::move(done)};
        cancellation = std::make_shared<std::atomic_bool>(false);
        auto token = cancellation;
        devices.mtp().pauseDiscovery(true);
        QMetaObject::invokeMethod(worker, [this, work = std::move(work), token] {
            jobCancellation = token;
            StorageOutcome outcome;
            try {
                if (token->load()) {
                    return;
                }
                if (!simulationError.isEmpty()) {
                    throw StorageFailure{simulationError};
                }
                agent->setCancellation(token);
                work();
            } catch (const StorageFailure &failure) {
                outcome.error = failure.message;
            } catch (const StorageCancelled &) {
                outcome.cancelled = true;
            }
            QMetaObject::invokeMethod(owner, [this, outcome, token] { complete(outcome, token); });
        });
        emit owner->busyChanged();
        emit owner->changed();
    }

    void interrupt()
    {
        cancellation->store(true);
        cancellation = std::make_shared<std::atomic_bool>(false);
        agentState.busy = false;
        devices.mtp().cancel();
        ejector.cancel();
        artifacts.stop();
    }

    StorageJobContext context()
    {
        return {jobCancellation, [this, token = jobCancellation](const StorageProgress &value) {
                    QMetaObject::invokeMethod(owner, [this, token, value] {
                        if (token->load()) {
                            return;
                        }
                        progressState = value;
                        emit owner->changed();
                    });
                }};
    }

    void storage(const DeviceInfo &device, const StorageWork &work)
    {
        auto ctx = context();
        ctx.check();
        if (simulation) {
            work(simulation->storage(), ctx);
            ctx.check();
            return;
        }
        if (device.transport == StorageTransport::Mtp) {
            devices.mtp().execute(device.storageBinding(), work, ctx);
            return;
        }
        FilesystemAccess access(device.storageBinding(), ctx);
        work(access, ctx);
        ctx.check();
    }

    void release(const DeviceInfo &device)
    {
        if (simulation) {
            main([this] { devices.setFixtureDevice({}); });
            return;
        }
        if (device.transport == StorageTransport::Mtp) {
            devices.mtp().release(device.storageBinding(), context());
            return;
        }
        awaitMain<bool>([this, device](const auto &done) {
            if (!devices.holdMount(device)) {
                throw StorageFailure{QStringLiteral("The selected Kindle connection changed.")};
            }
            ejector.eject(
                device.root, device.volume, [done](const QString &error) { done(true, error); });
        });
    }

    void prepareAgent(const SetupRequest &setup)
    {
        if (!agent->state().prepared) {
            agent->prepareBundle(setup);
        }
    }

    void stageAgent(const OperationStep &step, const SetupRequest &setup, const DeviceInfo &device)
    {
        prepareAgent(setup);
        storage(device,
                [payload = agent->payload()](StorageAccess &access, StorageJobContext &ctx) {
                    FillerStorage::run(FillerStatus::Action::Remove, access, ctx);
                    PayloadTransfer::stageFiles(access, ctx, payload);
                });
        if (step.browserUrl.isEmpty()) {
            return;
        }
        auto target = device.storageBinding();
        if (simulation) {
            target = {{}, {}, simulation->storageRoot(), {}};
        }
        auto ctx = context();
        BrowserState::prepare(target, step.browserUrl, step.clearBrowserLog, ctx);
    }

    void finishFiller(FillerStatus::Action action,
                      const DeviceInfo &device,
                      const FillerSpace &space,
                      const StorageOutcome &outcome)
    {
        if (!devices.current().sameStorage(device)) {
            fillerState = {};
            return;
        }
        if (outcome.succeeded()) {
            fillerState.space = space;
        }
        if (action == Filler::Action::Inspect && Filler::writesStorage(fillerState.action)) {
            return;
        }

        fillerState.action = action;
        fillerState.error = outcome.error;
        if (action == Filler::Action::Inspect || !outcome.error.isEmpty()) {
            fillerState.phase = FillerStatus::Phase::Idle;
        } else {
            fillerState.phase =
                outcome.cancelled ? FillerStatus::Phase::Stopped : FillerStatus::Phase::Finished;
        }
    }

    bool startFiller(FillerStatus::Action action,
                     const DeviceInfo &device,
                     Completion done = {},
                     std::function<void()> prepare = {})
    {
        if (!canStart(done)) {
            return false;
        }
        const bool inspect = action == FillerStatus::Action::Inspect;
        if (!inspect) {
            progressState = {};
            fillerState.action = action;
            fillerState.phase = FillerStatus::Phase::Running;
            fillerState.error.clear();
            fillerState.summary.clear();
        }
        auto space = std::make_shared<FillerSpace>();
        start(
            device.id,
            [this, device, action, space, prepare = std::move(prepare)] {
                if (prepare) {
                    prepare();
                }
                storage(device, [&](StorageAccess &access, StorageJobContext &ctx) {
                    *space = FillerStorage::run(action, access, ctx);
                });
            },
            [this, device, action, space, done = std::move(done)](const StorageOutcome &outcome) {
                finishFiller(action, device, *space, outcome);
                if (done) {
                    done(outcome);
                }
            });
        return true;
    }
};

DeviceJobs::DeviceJobs(bool physical,
                       DeviceSession &devices,
                       const AppCatalog &catalog,
                       QObject *parent)
    : QObject(parent), m_shell(this),
      m_private(std::make_unique<Private>(this, devices, catalog, physical))
{
    auto *d = m_private.get();
    connect(this, &DeviceJobs::agentChanged, this, [this, d] {
        const auto &agent = d->agentState;
        m_shell.setPeer(d->physical && agent.connected && agent.paired && agent.verified
                            ? agent.session
                            : QString{});
    });
    m_shell.startChannel = [d](const QString &peer, std::shared_ptr<ShellChannel> channel) {
        QMetaObject::invokeMethod(d->worker, [d, peer, channel = std::move(channel)] {
            if (channel->stopped) {
                return;
            }
            try {
                if (!d->agent->pairedTransport(peer).openShell(channel))
                    throw StorageFailure{tr("Reconnect your paired Kindle to open a shell.")};
                d->shellChannel = channel;
                d->poller->setInterval(16);
            } catch (const StorageFailure &failure) {
                channel->stopped = true;
                channel->ended(failure.message);
            }
        });
    };
    connect(&devices, &DeviceSession::storageChanged, this, [this, d] {
        if (d->active && d->fillerState.busy()) {
            d->progressState = {};
            d->fillerState.space = {};
            cancel();
            return;
        }
        if (!d->active) {
            d->progressState = {};
        }
        const bool wasBusy = busy();
        d->fillerState = {};
        if (busy() != wasBusy) {
            emit busyChanged();
        }
        emit changed();
    });
    QMetaObject::invokeMethod(d->worker, [d] { d->initialize(); });
}

DeviceJobs::~DeviceJobs() = default;

bool DeviceJobs::busy() const
{
    return m_private->active.has_value() || m_private->agentState.busy ||
           m_private->fillerState.busy();
}

QString DeviceJobs::writingDevice() const
{
    return m_private->active ? m_private->active->target : QString{};
}

bool DeviceJobs::simulated() const
{
    return !m_private->physical;
}

AgentStatus DeviceJobs::agentStatus() const
{
    return m_private->agentState;
}

const QVariantList &DeviceJobs::pairedDevices() const
{
    return m_private->pairedDevices;
}

void DeviceJobs::refreshPairedDevices()
{
    auto *d = m_private.get();
    QMetaObject::invokeMethod(d->worker, [d] {
        if (d->agent) {
            d->publishPairedDevices();
        }
    });
}

DownloadStatus DeviceJobs::downloads() const
{
    return m_private->downloadState;
}

StorageProgress DeviceJobs::progress() const
{
    return m_private->progressState;
}

FillerStatus DeviceJobs::fillerStatus() const
{
    auto status = m_private->fillerState;
    if (status.finished() && status.summary.isEmpty()) {
        status.summary = QCoreApplication::translate(
            "FillerManager",
            status.action == Filler::Action::Remove
                ? "Oxygen’s filler files and downloaded updates have been removed."
                : "Storage is ready.");
    }
    return status;
}

void DeviceJobs::runStep(const OperationStep &step,
                         const SetupRequest &setup,
                         const DeviceInfo &device,
                         bool reserveStorage,
                         bool nativeSetup,
                         Completion done)
{
    auto *d = m_private.get();
    if (step.action == StepAction::PrepareStorage || step.action == StepAction::FinishStorage) {
        const bool preparing = step.action == StepAction::PrepareStorage;
        const auto action = preparing && reserveStorage ? FillerStatus::Action::Create
                                                        : FillerStatus::Action::Remove;
        d->startFiller(action, device, std::move(done), [d, setup, preparing, nativeSetup] {
            if (d->simulation) {
                d->simulation->setSetup(setup);
            }
            if (preparing && nativeSetup) {
                d->prepareAgent(setup);
            }
        });
        return;
    }
    if (!d->canStart(done)) {
        return;
    }
    d->progressState = {};
    d->start(
        step.needsStorage() ? device.id : QString(),
        [=] {
            if (d->simulation) {
                d->simulation->setSetup(setup);
            }
            auto &agent = *d->agent;
            switch (step.action) {
            case StepAction::StageAgent:
                d->stageAgent(step, setup, device);
                break;
            case StepAction::Eject:
                d->release(device);
                break;
            case StepAction::ConnectAgent:
                agent.connectPrepared();
                break;
            case StepAction::InstallApps:
                if (!agent.state().connected) {
                    agent.connectPrepared();
                }
                agent.installApps(setup.apps);
                break;
            case StepAction::FinishSetup:
                if (!agent.state().connected) {
                    agent.connectPrepared();
                }
                agent.finishSetup();
                break;
            case StepAction::PrepareStorage:
            case StepAction::FinishStorage:
            case StepAction::Manual:
            case StepAction::WaitStorage:
                break;
            }
        },
        std::move(done));
}

void DeviceJobs::runAgent(AgentAction action, Completion done)
{
    auto *d = m_private.get();
    if (d->canStart(done)) {
        d->progressState = {};
        d->start({}, [d, action = std::move(action)] { action(*d->agent); }, std::move(done));
    }
}

bool DeviceJobs::filler(FillerStatus::Action action, const DeviceInfo &device)
{
    return (action == Filler::Action::Inspect || Filler::writesStorage(action)) &&
           m_private->startFiller(action, device);
}

void DeviceJobs::readWifi(const QString &peer, bool scan)
{
    auto networks = std::make_shared<QVariantMap>();
    runAgent(
        [this, peer, scan, networks](AgentClient &agent) {
            *networks = m_private->simulation
                            ? m_private->simulation->wifiNetworks(peer)
                            : WifiNetworks::read(agent.pairedTransport(peer), scan);
        },
        [this, peer, networks](const StorageOutcome &outcome) {
            emit wifiRead(peer,
                          *networks,
                          outcome.cancelled ? tr("Reading networks was interrupted.")
                                            : outcome.error);
        });
}

QString DeviceJobs::wifiValidationError(const QString &ssid,
                                        const QString &security,
                                        const QString &password) const
{
    return WifiNetworks::validationError(ssid, security, password);
}

void DeviceJobs::addWifi(const QString &peer,
                         const QString &ssid,
                         const QString &security,
                         const QString &password)
{
    auto networks = std::make_shared<QVariantMap>();
    runAgent(
        [this, peer, ssid, security, password, networks](AgentClient &agent) {
            if (m_private->simulation) {
                const auto error = WifiNetworks::validationError(ssid, security, password);
                if (!error.isEmpty())
                    throw StorageFailure{error};
                m_private->simulation->addWifiNetwork(peer, ssid, security);
                *networks = m_private->simulation->wifiNetworks(peer);
            } else {
                *networks =
                    WifiNetworks::add(agent.pairedTransport(peer), ssid, security, password);
            }
        },
        [this, peer, ssid, networks](const StorageOutcome &outcome) {
            emit wifiAdded(peer,
                           ssid,
                           *networks,
                           outcome.cancelled ? tr("Adding the network was interrupted.")
                                             : outcome.error);
        });
}

void DeviceJobs::cancel()
{
    auto *d = m_private.get();
    const bool waitForStorage = d->active && d->fillerState.busy();
    if (waitForStorage) {
        if (d->fillerState.cancelling()) {
            return;
        }
        d->fillerState.phase = FillerStatus::Phase::Stopping;
    } else if (d->fillerState.busy()) {
        d->fillerState.phase = FillerStatus::Phase::Stopped;
    }
    d->interrupt();
    auto token = d->cancellation;
    QMetaObject::invokeMethod(d->worker, [d, token, waitForStorage] {
        d->jobCancellation = token;
        if (d->agent) {
            d->agent->setCancellation(token);
            d->agent->cancel();
        }
        if (waitForStorage) {
            QMetaObject::invokeMethod(d->owner, [d, token] { d->complete({{}, true}, token); });
        }
    });
    if (waitForStorage) {
        emit changed();
    } else {
        d->complete({{}, true}, token);
    }
}

void DeviceJobs::reset()
{
    auto *d = m_private.get();
    d->interrupt();
    d->releaseJob();
    QMetaObject::invokeMethod(d->worker, [d, token = d->cancellation] {
        if (d->agent) {
            d->agent->reset();
            d->jobCancellation = token;
            d->agent->setCancellation(token);
        }
    });
    d->agentState = {};
    d->downloadState = {};
    d->progressState = {};
    d->fillerState = {};
    emit busyChanged();
    emit agentChanged();
    emit changed();
}

void DeviceJobs::identify(const QString &identity, const QString &session)
{
    auto *d = m_private.get();
    QMetaObject::invokeMethod(d->worker, [d, identity, session] {
        if (d->agent) {
            d->agent->identify(identity, session);
        }
    });
}

void DeviceJobs::setFixture(const DeviceFixture &fixture)
{
    auto *d = m_private.get();
    if (d->physical) {
        return;
    }
    QMetaObject::invokeMethod(d->worker, [d, fixture] {
        if (d->simulation) {
            try {
                d->simulation->setFixture(fixture);
                d->poller->stop();
                if (fixture.agent.paired) {
                    d->publishPairedDevices();
                }
                d->simulationError.clear();
            } catch (const StorageFailure &failure) {
                d->simulationError = failure.message;
            }
        }
        if (!d->simulationError.isEmpty()) {
            QMetaObject::invokeMethod(d->owner, [d, error = d->simulationError] {
                d->agentState.error = error;
                emit d->owner->agentChanged();
                emit d->owner->changed();
            });
        }
    });
    const bool wasBusy = busy();
    d->agentState = fixture.agent;
    if (!d->agentState.connected) {
        d->agentState.clearConnection();
    }
    d->downloadState = fixture.downloads;
    if (!d->active) {
        d->fillerState = fixture.filler;
        d->progressState = fixture.progress;
    }
    if (busy() != wasBusy) {
        emit busyChanged();
    }
    emit agentChanged();
    emit changed();
}

void DeviceJobs::setConnected(bool connected)
{
    auto *d = m_private.get();
    if (d->physical) {
        return;
    }
    if (!connected && d->agentState.connected) {
        d->agentState.clearConnection();
        emit agentChanged();
        emit changed();
    }
    QMetaObject::invokeMethod(d->worker, [d, connected] {
        if (d->simulation) {
            d->simulation->setConnected(connected);
            d->agent->poll();
        }
    });
}

void DeviceJobs::checkAgentAvailability()
{
    auto *d = m_private.get();
    const auto token = d->cancellation;
    QMetaObject::invokeMethod(d->worker, [d, token] {
        if (token->load() || !d->agent || !d->agent->transportAvailable()) {
            return;
        }
        QMetaObject::invokeMethod(d->owner, [d, token] {
            if (token == d->cancellation) {
                emit d->owner->agentAvailable();
            }
        });
    });
}
