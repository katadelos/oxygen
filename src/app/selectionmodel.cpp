#include "selectionmodel.h"

#include "catalog/unlockcatalog.h"
#include "kindleusb.h"
#include "operations/devicejobs.h"
#include "preferences.h"

#include <QCoreApplication>
#include <QJsonObject>

#include <algorithm>

namespace
{
QString translated(const char *text)
{
    return QCoreApplication::translate("Workflow", text);
}

} // namespace

SelectionModel::SelectionModel(const Preferences &preferences, const DeviceJobs &jobs)
    : m_preferences(preferences), m_jobs(jobs)
{
    connect(&preferences, &Preferences::skipFillerChanged, this, &SelectionModel::changed);
    connect(&preferences, &Preferences::languageChanged, this, &SelectionModel::changed);
    connect(this, &SelectionModel::changed, this, &SelectionModel::appsChanged);
    connect(&jobs, &DeviceJobs::agentChanged, this, [this] {
        removeUnavailable(m_jobs.agentStatus());
        emit appsChanged();
    });
}

UnlockMethod SelectionModel::method() const
{
    const auto value = UnlockCatalog::select({m_modelId, m_firmware, m_selectedMethod});
    return {value.value("id").toString(),
            value.value("name").toString(),
            value.value("tooling").toString(),
            value.value("offline").toBool()};
}

void SelectionModel::setSelectedMethod(const QString &id)
{
    if (m_selectedMethod == id) {
        return;
    }
    const auto choices = UnlockCatalog::choices(m_modelId, m_firmware);
    if (!id.isEmpty() && std::none_of(choices.cbegin(), choices.cend(), [&](const auto &choice) {
            return choice.toObject().value("id") == id;
        })) {
        return;
    }
    m_selectedMethod = id;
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
    m_selectedMethod.clear();
    removeUnavailable({});
    emit changed();
}

void SelectionModel::removeUnavailable(const AgentStatus &agent)
{
    m_selectedTools.removeIf(
        [&](const QString &id) { return !selectable(AppCatalog::find(id), agent); });
}

void SelectionModel::reset()
{
    m_selectedMethod.clear();
    m_selectedTools.clear();
    emit changed();
}

QString SelectionModel::deviceName() const
{
    for (const auto &device : knownKindleModels()) {
        if (device.id == m_modelId) {
            return translated(device.label.toUtf8().constData());
        }
    }
    return translated("No Kindle selected");
}

bool SelectionModel::firmwareValid() const
{
    return UnlockCatalog::firmwareValid(m_firmware);
}

QString SelectionModel::otaStatus() const
{
    return UnlockCatalog::otaStatus(m_modelId);
}

bool SelectionModel::fillerEnabled() const
{
    return !nativeSetup() && fillerRecommended() && !skipFiller() && !offlineMethod();
}

QString SelectionModel::fillerDetail() const
{
    if (nativeSetup()) {
        return translated("Oxygen keeps storage available for the complete offline bundle.");
    }
    if (otaStatus() == "retired") {
        return translated(
            "This model is no longer receiving firmware updates. Filler files are not needed.");
    }
    if (skipFiller()) {
        return translated("Filler preparation is disabled in Advanced settings.");
    }
    if (offlineMethod()) {
        return translated("This unlock works offline. Filler files are not needed.");
    }
    if (fillerRecommended()) {
        return translated(
            "This model still receives firmware updates. Filler files reserve space to prevent an "
            "update during unlocking.");
    }
    return m_modelId.isEmpty()
               ? translated("Connect your Kindle to check whether filler files are needed.")
               : translated("OTA support has not been confirmed for this model. Oxygen will not "
                            "create filler files automatically.");
}

QString SelectionModel::compatibilityTitle() const
{
    return UnlockCatalog::compatibilityTitle(m_modelId, m_firmware, compatible());
}

QString SelectionModel::compatibilityDetail() const
{
    return UnlockCatalog::compatibilityDetail(m_modelId, m_firmware, compatible());
}

QString SelectionModel::unavailableReason(const AppCatalog::App &app,
                                          const AgentStatus &agent) const
{
    auto reason = app.unavailableReason(m_modelId, m_firmware);
    if (reason.isEmpty() && agent.catalogueKnown && app.id != AppCatalog::KOReaderId &&
        !agent.availablePackages.contains(app.id)) {
        return translated("Not available in this Kindle’s package feed.");
    }
    return reason;
}

bool SelectionModel::selectionReady() const
{
    const auto agent = m_jobs.agentStatus();
    if (m_selectedTools.isEmpty() || (!agent.setupComplete && !nativeSetup())) {
        return false;
    }
    return std::all_of(m_selectedTools.cbegin(), m_selectedTools.cend(), [&](const QString &id) {
        return selectable(AppCatalog::find(id), agent);
    });
}

bool SelectionModel::selectable(const AppCatalog::App *app, const AgentStatus &agent) const
{
    return app && !agent.installedApps.contains(app->id) &&
           unavailableReason(*app, agent).isEmpty();
}

bool SelectionModel::setToolSelected(const QString &id, bool selected)
{
    const auto *app = AppCatalog::find(id);
    if (selected ? !selectable(app, m_jobs.agentStatus()) : !app) {
        return false;
    }
    if (selected == m_selectedTools.contains(id)) {
        return true;
    }
    if (selected) {
        m_selectedTools.append(id);
        m_selectedTools.sort();
    } else {
        m_selectedTools.removeOne(id);
    }
    emit changed();
    return true;
}

QVariantList SelectionModel::appChoices() const
{
    const auto agent = m_jobs.agentStatus();
    QVariantList result;
    for (const auto &app : AppCatalog::entries()) {
        const auto reason = unavailableReason(app, agent);
        const bool installed = agent.installedApps.contains(app.id);
        result.append(QVariantMap{
            {"id", app.id},
            {"name", app.name},
            {"description",
             QCoreApplication::translate("AppCatalog", app.description.toUtf8().constData())},
            {"available", reason.isEmpty()},
            {"reason", reason},
            {"selected", m_selectedTools.contains(app.id) && reason.isEmpty() && !installed},
            {"installed", installed},
            {"keepsReaderFiles", app.id == AppCatalog::KOReaderId},
            {"category",
             QCoreApplication::translate("AppCatalog", app.category.toUtf8().constData())},
            {"glyph", app.glyph}});
    }
    return result;
}

QVariantList SelectionModel::deviceChoices()
{
    QVariantList result{QVariantMap{
        {"id", ""}, {"label", QCoreApplication::translate("AppView", "Choose your Kindle")}}};
    for (const auto &device : knownKindleModels()) {
        result.append(QVariantMap{{"id", device.id},
                                  {"label", translated(device.label.toUtf8().constData())}});
    }
    return result;
}

QVariantList SelectionModel::methodChoices() const
{
    QVariantList result;
    for (const auto &choice : UnlockCatalog::choices(m_modelId, m_firmware)) {
        const auto method = choice.toObject();
        result.append(QVariantMap{{"id", method.value("id").toString()},
                                  {"name", method.value("name").toString()},
                                  {"detail", method.value("detail").toString()},
                                  {"resetsDevice", method.value("resetsDevice").toBool()}});
    }
    return result;
}
