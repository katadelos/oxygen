#include "deviceentry.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace
{
QString modelName(const QString &label)
{
    return QCoreApplication::translate("Workflow", label.toUtf8().constData());
}

QString shortModelName(const QString &full)
{
    static const QRegularExpression year(R"(\s+\(\d{4}(?:/\d{4})?\)$)");
    const auto family = QString(full).remove(year);
    QString name = family;
    for (const auto &model : knownKindleModels()) {
        auto label = modelName(model.label);
        if (label != full && label.remove(year) == family) {
            name = full;
            break;
        }
    }
    static const QRegularExpression prefix(R"(^Kindle (?=[A-Za-z]))");
    return name.remove(prefix);
}

QString channel(const DeviceInfo *reader, const DeviceEntry &entry)
{
    if (entry.managed) {
        return QCoreApplication::translate("AppView", "SSH over USB");
    }
    if (!entry.connectionError.isEmpty()) {
        return QCoreApplication::translate("DevicePage", "Connection failed");
    }
    if (!reader) {
        return QCoreApplication::translate("DevicePage", "Offline");
    }
    if (reader->transport == StorageTransport::Mtp) {
        return QCoreApplication::translate("AppView", "MTP");
    }
    return reader->root.isEmpty()
               ? QCoreApplication::translate("AppView", "USB · waiting for storage")
               : QCoreApplication::translate("AppView", "File storage");
}

QString displayName(const QString &model, const QString &label, const DeviceInfo *reader)
{
    const auto name = label.isEmpty() ? kindleModelLabel(model) : label;
    if (!name.isEmpty()) {
        return modelName(name);
    }
    if (reader && !reader->name.isEmpty()) {
        return reader->name;
    }
    return QCoreApplication::translate("HomePage", "Kindle");
}

DeviceEntry entryFor(const DeviceInfo *reader,
                     const PairedDevice &pairing,
                     const AgentStatus &agent,
                     const QString &selected)
{
    DeviceEntry entry;
    entry.pairing = pairing;
    const bool saved = !pairing.id.isEmpty();
    const bool sameSession = !pairing.session.isEmpty() && pairing.session == agent.session;
    if (sameSession) {
        entry.connectionError = agent.connectionError;
    }
    if (agent.connected) {
        entry.managed = saved ? sameSession || pairing.id == agent.deviceIdentity
                              : !reader || reader->matches(agent.deviceIdentity, agent.session);
    }
    entry.paired = saved || (entry.managed && agent.paired);
    entry.setupComplete = entry.managed ? agent.setupComplete : pairing.setupComplete;
    entry.current = agent.connected ? entry.managed : reader && reader->id == selected;
    entry.online = reader || entry.managed || !entry.connectionError.isEmpty();
    entry.connection = channel(reader, entry);
    if (reader) {
        entry.readerId = reader->id;
    }
    entry.model = reader ? reader->model : pairing.model;
    if (entry.managed && !agent.model.isEmpty()) {
        entry.model = agent.model;
    }

    if (entry.managed && !agent.firmware.isEmpty()) {
        entry.firmware = agent.firmware;
    } else if (reader && !reader->firmware.isEmpty()) {
        entry.firmware = reader->firmware;
        entry.firmwareEntered = reader->firmwareFromSettings;
    } else if (reader && !reader->enteredFirmware.isEmpty()) {
        entry.firmware = reader->enteredFirmware;
        entry.firmwareEntered = true;
    } else {
        entry.firmware = pairing.firmware;
    }
    entry.name = displayName(entry.model, pairing.label, reader);
    return entry;
}
} // namespace

QString DeviceEntries::readerName(const DeviceInfo &reader)
{
    return displayName(reader.model, {}, &reader);
}

DeviceEntries DeviceEntries::collect(const QList<DeviceInfo> &readers,
                                     const QString &selected,
                                     const DeviceInfo *observed,
                                     const QList<PairedDevice> &pairings,
                                     const AgentStatus &agent)
{
    DeviceEntries result;
    QSet<QString> matched;
    QHash<QString, int> labels;
    for (const auto &pairing : pairings) {
        const auto match =
            std::find_if(readers.cbegin(), readers.cend(), [&](const DeviceInfo &reader) {
                return reader.matches(pairing.id, pairing.session);
            });
        const auto *reader = match == readers.cend() ? nullptr : &*match;
        if (reader) {
            matched.insert(reader->id);
        }
        result.rows.append(entryFor(reader, pairing, agent, selected));
        ++labels[pairing.label];
        result.hasSetup |= pairing.setupComplete;
    }
    for (const auto &reader : readers) {
        if (!matched.contains(reader.id)) {
            result.rows.append(entryFor(&reader, {}, agent, selected));
        }
    }
    if (agent.connected && std::none_of(result.rows.cbegin(),
                                        result.rows.cend(),
                                        [](const DeviceEntry &entry) { return entry.managed; })) {
        result.rows.append(entryFor(nullptr, {}, agent, selected));
    }
    std::stable_partition(result.rows.begin(), result.rows.end(), [](const DeviceEntry &entry) {
        return entry.online;
    });
    for (auto &entry : result.rows) {
        entry.duplicateName = labels.value(entry.pairing.label) > 1;
        if (entry.current) {
            result.current = entry;
        }
        if (!entry.connectionError.isEmpty()) {
            result.failed = entry;
        }
    }
    const auto observedModel = observed ? observed->model : QString{};
    const auto model = agent.connected ? agent.model : observedModel;
    if (!model.isEmpty() && model != "UNKNOWN") {
        result.connectedName = modelName(kindleModelLabel(model));
        result.shortName = shortModelName(result.connectedName);
    }
    return result;
}
