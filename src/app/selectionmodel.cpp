#include "selectionmodel.h"

#include "kindleusb.h"
#include "operations/devicejobs.h"
#include "preferences.h"

#include <QCollator>
#include <QCoreApplication>
#include <QSet>
#include <QVersionNumber>

#include <algorithm>
#include <optional>
#include <tuple>
#include <utility>

namespace
{
auto storeInventory(const AgentStatus &agent)
{
    return std::tie(agent.model,
                    agent.platform,
                    agent.verified,
                    agent.catalogueKnown,
                    agent.availablePackages,
                    agent.inventoryKnown,
                    agent.installedApps,
                    agent.essentialPackages,
                    agent.expectedPackages,
                    agent.requiredBy);
}

QStringList parentNames(const AppCatalog &catalog, const QStringList &ids)
{
    QStringList names;
    names.reserve(ids.size());
    for (const auto &id : ids) {
        const auto *app = catalog.find(id);
        names.append(app ? app->name : id);
    }
    return names;
}

struct Availability {
    enum State : quint8 {
        Available,
        Unavailable,
        Unknown
    };

    State state = Available;
    QString reason;
};

struct StoreTarget {
    StoreTarget(const SelectionModel &selection,
                const AgentStatus &agent,
                const AppCatalog &catalog)
    {
        sameModel = selection.modelIdentified() && agent.model == selection.modelId();
        platform = sameModel && agent.verified && !agent.platform.isEmpty()
                       ? agent.platform
                       : AppCatalog::platformForDevice(selection.modelId(), selection.firmware());
        hasIndex = catalog.hasIndex(platform);
        if (selection.firmwareValid()) {
            firmware = QVersionNumber::fromString(selection.firmware()).normalized();
        }
        if (platform.isEmpty() && selection.modelIdentified()) {
            if (AppCatalog::platformDependsOnFirmware(selection.modelId())) {
                missingPlatform = missingFirmware();
            } else {
                missingPlatform = {
                    Availability::Unavailable,
                    QCoreApplication::translate("AppCatalog", "Not available for this Kindle.")};
            }
        }
        if (sameModel && agent.catalogueKnown && agent.platform == platform) {
            deviceFeed.emplace(agent.availablePackages.cbegin(), agent.availablePackages.cend());
        }
    }

    QString platform;
    bool sameModel = false;

    Availability availability(const AppCatalog::App &app) const
    {
        if (platform.isEmpty()) {
            return missingPlatform;
        }
        if (deviceFeed && app.id != AppCatalog::KOReaderId) {
            if (!deviceFeed->contains(app.id)) {
                return {Availability::Unavailable,
                        QCoreApplication::translate(
                            "Workflow", "Not available in this Kindle’s package feed.")};
            }
        } else if (!app.platforms.contains(platform)) {
            if (!hasIndex && app.id != AppCatalog::KOReaderId) {
                return {Availability::Unknown,
                        SelectionModel::tr(
                            "Availability on %1 is unknown until its package list loads.")
                            .arg(platform)};
            }
            return {Availability::Unavailable,
                    SelectionModel::tr("No build for %1.").arg(platform)};
        }
        if (!app.minimumFirmware.isEmpty()) {
            if (firmware.isNull()) {
                return missingFirmware();
            }
            if (firmware < QVersionNumber::fromString(app.minimumFirmware).normalized()) {
                return {Availability::Unavailable,
                        QCoreApplication::translate("AppCatalog",
                                                    "Requires Kindle firmware %1 or later.")
                            .arg(app.minimumFirmware)};
            }
        }
        return {};
    }

  private:
    static Availability missingFirmware()
    {
        return {Availability::Unknown,
                SelectionModel::tr("Enter the Kindle firmware to check compatibility.")};
    }

    QVersionNumber firmware;
    Availability missingPlatform;
    std::optional<QSet<QString>> deviceFeed;
    bool hasIndex = false;
};

} // namespace

SelectionModel::SelectionModel(const Preferences &preferences,
                               const DeviceJobs &jobs,
                               AppCatalog &catalog)
    : m_preferences(preferences), m_jobs(jobs), m_catalog(catalog)
{
    connect(&preferences, &Preferences::skipFillerChanged, this, &SelectionModel::changed);
    connect(&preferences, &Preferences::languageChanged, this, [this] {
        translateMethods();
        catalogUpdated();
    });
    connect(&catalog, &AppCatalog::changed, this, &SelectionModel::catalogUpdated);
    connect(&catalog, &AppCatalog::statusChanged, this, &SelectionModel::catalogChanged);
    connect(&jobs, &DeviceJobs::agentChanged, this, [this] {
        const auto agent = m_jobs.agentStatus();
        const bool inventoryChanged = storeInventory(agent) != storeInventory(m_lastInventory);
        if (!inventoryChanged && agent.setupComplete == m_lastInventory.setupComplete) {
            return;
        }
        m_lastInventory = agent;
        if (inventoryChanged) {
            refreshChoices();
        }
        emit changed();
    });
    m_lastInventory = m_jobs.agentStatus();
    refreshMethods();
    catalogUpdated();
}

void SelectionModel::catalogsReady()
{
    refreshMethods();
    emit changed();
}

void SelectionModel::refreshMethods()
{
    m_methods = UnlockCatalog::matchingMethods(m_modelId, m_firmware);
    m_selectedMethod = m_methods.find(m_selectedMethod.id);
    m_otaStatus = UnlockCatalog::otaStatus(m_modelId);
    translateMethods();
}

void SelectionModel::translateMethods()
{
    m_methodChoices = m_methods.choices();
    m_compatibility = UnlockCatalog::compatibility(m_modelId, m_firmware, compatible());
}

void SelectionModel::setSelectedMethod(const QString &id)
{
    if (m_selectedMethod.id == id) {
        return;
    }
    const auto choice = m_methods.find(id);
    if (choice.id != id) {
        return;
    }
    m_selectedMethod = choice;
    translateMethods();
    emit changed();
}

bool SelectionModel::skipFiller() const
{
    return m_preferences.skipFiller();
}

void SelectionModel::setDevice(const QString &id, const QString &firmware)
{
    const auto cleaned = firmware.trimmed();
    if (m_modelId == id && m_firmware == cleaned) {
        return;
    }
    m_modelId = id;
    m_firmware = cleaned;
    m_selectedMethod = {};
    refreshMethods();
    refreshChoices();
    emit changed();
}

void SelectionModel::reset()
{
    m_selectedMethod = {};
    translateMethods();
    if (!m_selectedApps.isEmpty()) {
        m_selectedApps.clear();
        emit selectedAppsChanged();
    }
    emit changed();
}

QString SelectionModel::deviceName() const
{
    const auto label = kindleModelLabel(m_modelId);
    return label.isEmpty() ? QCoreApplication::translate("Workflow", "No Kindle selected")
                           : QCoreApplication::translate("Workflow", label.toUtf8().constData());
}

bool SelectionModel::firmwareValid() const
{
    return UnlockCatalog::firmwareValid(m_firmware);
}

bool SelectionModel::fillerEnabled() const
{
    return !nativeSetup() && fillerRecommended() && !skipFiller() && !offlineMethod();
}

QString SelectionModel::fillerDetail() const
{
    if (nativeSetup()) {
        return QCoreApplication::translate(
            "Workflow", "Oxygen keeps storage available for the complete offline bundle.");
    }
    if (otaStatus() == "retired") {
        return QCoreApplication::translate(
            "Workflow",
            "This model is no longer receiving firmware updates. Filler files are not needed.");
    }
    if (skipFiller()) {
        return QCoreApplication::translate("Workflow",
                                           "Filler preparation is disabled in Advanced settings.");
    }
    if (offlineMethod()) {
        return QCoreApplication::translate(
            "Workflow", "This unlock works offline. Filler files are not needed.");
    }
    if (fillerRecommended()) {
        return QCoreApplication::translate(
            "Workflow",
            "This model still receives firmware updates. Filler files reserve space to prevent an "
            "update during unlocking.");
    }
    return m_modelId.isEmpty()
               ? QCoreApplication::translate(
                     "Workflow", "Connect your Kindle to check whether filler files are needed.")
               : QCoreApplication::translate(
                     "Workflow",
                     "OTA support has not been confirmed for this model. Oxygen will not "
                     "create filler files automatically.");
}

bool SelectionModel::selectionReady() const
{
    if (m_selectedApps.isEmpty()) {
        return false;
    }
    const bool setupReady = m_lastInventory.setupComplete
                                ? modelIdentified() && m_lastInventory.model == m_modelId
                                : nativeSetup();
    return setupReady &&
           std::all_of(m_selectedApps.keyBegin(),
                       m_selectedApps.keyEnd(),
                       [this](const QString &id) { return m_selectable.contains(id); });
}

bool SelectionModel::setToolSelected(const QString &id, bool selected)
{
    if (selected) {
        if (m_selectedApps.contains(id)) {
            return true;
        }
        const auto choice = m_selectable.constFind(id);
        if (choice == m_selectable.cend()) {
            return false;
        }
        m_selectedApps.insert(id, choice.value());
    } else if (!m_selectedApps.remove(id)) {
        return m_catalog.find(id) != nullptr;
    }
    emit selectedAppsChanged();
    emit changed();
    return true;
}

void SelectionModel::catalogUpdated()
{
    m_orderedApps = m_catalog.entries().values();
    const QCollator collator(QLocale(m_preferences.language()));
    std::sort(m_orderedApps.begin(), m_orderedApps.end(), [&](const auto &left, const auto &right) {
        const int order = collator.compare(left.name, right.name);
        return order ? order < 0 : left.id < right.id;
    });

    m_categories.clear();
    for (const auto &category : m_catalog.categories()) {
        m_categories.append(
            QCoreApplication::translate("AppCatalog", category.toUtf8().constData()));
    }
    refreshChoices();
    emit changed();
}

void SelectionModel::refreshChoices()
{
    const auto &agent = m_lastInventory;
    const StoreTarget target(*this, agent, m_catalog);
    m_platform = target.platform;
    const QSet<QString> installedIds(agent.installedApps.cbegin(), agent.installedApps.cend());

    m_appChoices.clear();
    m_appChoices.reserve(m_orderedApps.size());
    m_selectable.clear();
    m_selectable.reserve(m_orderedApps.size());
    QMap<QString, QString> selected;
    for (const auto &app : std::as_const(m_orderedApps)) {
        const auto support = target.availability(app);
        const bool installed = target.sameModel && installedIds.contains(app.id);
        const bool available = support.state == Availability::Available;
        if (!installed && available) {
            m_selectable.insert(app.id, app.name);
        }
        if (!installed && support.state != Availability::Unavailable &&
            m_selectedApps.contains(app.id)) {
            selected.insert(app.id, app.name);
        }
        m_appChoices.append(QVariantMap{
            {"id", app.id},
            {"name", app.name},
            {"description",
             QCoreApplication::translate("AppCatalog", app.description.toUtf8().constData())},
            {"category",
             QCoreApplication::translate("AppCatalog", app.category.toUtf8().constData())},
            {"categoryId", app.category},
            {"platforms", app.platforms},
            {"keepsReaderFiles", app.id == AppCatalog::KOReaderId},
            {"iconUrl", app.iconUrl.toString()},
            {"logoUrl", app.logoUrl.toString()},
            {"heroImage", app.heroImage.toString()},
            {"heroColor", app.heroColor},
            {"featuredOrder", app.featuredOrder},
            {"recommendedOrder", app.recommendedOrder},
            {"available", available},
            {"compatibilityUnknown", support.state == Availability::Unknown},
            {"reason", support.reason},
            {"installed", installed},
            {"removable", installed && agent.canRemove(app.id)},
            {"requiredBy",
             installed ? parentNames(m_catalog, agent.requiredBy.value(app.id).toStringList())
                       : QStringList{}},
            {"isCore", installed && agent.isCore(app.id)},
            {"version", app.version(m_platform)}});
    }
    const bool selectionChanged = m_selectedApps != selected;
    m_selectedApps = std::move(selected);
    emit appsChanged();
    if (selectionChanged) {
        emit selectedAppsChanged();
    }
}

bool SelectionModel::canRemove(const QString &id) const
{
    const auto &agent = m_lastInventory;
    return modelIdentified() && agent.model == m_modelId && m_catalog.find(id) &&
           agent.canRemove(id);
}

QVariantList SelectionModel::deviceChoices()
{
    QVariantList result{QVariantMap{
        {"id", ""}, {"label", QCoreApplication::translate("AppView", "Choose your Kindle")}}};
    for (const auto &device : knownKindleModels()) {
        result.append(QVariantMap{
            {"id", device.id},
            {"label", QCoreApplication::translate("Workflow", device.label.toUtf8().constData())}});
    }
    return result;
}
