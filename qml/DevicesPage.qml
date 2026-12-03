pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

SurfacePage {
    id: page
    title: qsTranslate("Sidebar", "Devices")
    showBack: false
    maxContentWidth: Theme.workspaceWidth
    headerAction: entries.length && !pairings.length ? openAppsAction : null
    readonly property var pairings: oxygen.jobs.pairedDevices
    readonly property var readers: oxygen.devices.devices
    readonly property bool managing: oxygen.jobs.agent.connected
    readonly property string managedId: oxygen.jobs.agent.deviceIdentity
    readonly property string managedSession: oxygen.jobs.agent.session
    readonly property var entries: {
        const connected = [];
        const offline = [];
        const pairedReaders = new Set();
        for (const pairing of pairings) {
            const reader = readers.find(item => sameDevice(pairing.id, pairing.session, item.id, item.oxygenSession));
            const managed = managing && (sameDevice(pairing.id, pairing.session, managedId, managedSession) ||
                (reader && sameDevice(reader.id, reader.oxygenSession, managedId, managedSession)));
            if (reader) pairedReaders.add(reader.id);
            const online = !!reader || managed;
            (online ? connected : offline).push({pairing, reader, managed, online});
        }
        for (const reader of readers) {
            if (!pairedReaders.has(reader.id)) {
                const managed = managing && sameDevice(reader.id, reader.oxygenSession, managedId, managedSession);
                connected.push({reader, managed, online: true});
            }
        }
        if (managing && !connected.some(device => device.managed))
            connected.push({managed: true, online: true});
        return connected.concat(offline);
    }
    function sameDevice(id, session, otherId, otherSession) {
        return (!!id && id === otherId) || (!!session && session === otherSession);
    }
    function openDevice(entry) {
        if (entry.pairing) oxygen.showPairedDevice(entry.pairing.id);
        else if (entry.managed || (entry.reader && oxygen.devices.select(entry.reader.id)))
            oxygen.surface = App.Surface.Device;
    }

    Component {
        id: openAppsAction
        ActionButton {
            text: qsTr("Open Apps")
            implicitHeight: 34
            onClicked: oxygen.surface = App.Surface.Home
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.topMargin: Math.min(80, page.height * 0.12)
        visible: !page.entries.length
        spacing: 10
        KindleIcon { Layout.alignment: Qt.AlignHCenter; Layout.bottomMargin: 6 }
        Text {
            Layout.fillWidth: true
            text: qsTr("No devices")
            font.family: Theme.display; font.pixelSize: Theme.sectionSize; font.weight: Font.DemiBold
            color: Theme.ink; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("Connect a Kindle over USB to see its details or set it up.")
            font.family: Theme.body; font.pixelSize: Theme.bodySize; color: Theme.secondary
            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
        }
        ActionButton {
            Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 6
            text: qsTr("Open Apps")
            onClicked: oxygen.surface = App.Surface.Home
        }
    }

    ColumnLayout {
        Layout.fillWidth: true; spacing: 0
        visible: page.entries.length > 0
        Repeater {
            model: page.entries
            delegate: ColumnLayout {
                id: groupRow
                required property var modelData
                required property int index
                readonly property bool startsGroup: index === 0 || page.entries[index - 1]?.online !== modelData.online
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: 0

                Text {
                    visible: groupRow.startsGroup
                    Layout.fillWidth: true; Layout.topMargin: groupRow.index ? Theme.sectionGap : 0
                    Layout.bottomMargin: 10
                    text: groupRow.modelData.online ? qsTr("Connected") : qsTr("Paired devices")
                    color: Theme.ink; font.family: Theme.display; font.pixelSize: Theme.sectionSize
                    font.weight: Font.DemiBold; wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
                ItemDelegate {
                    id: row
                    readonly property var entry: groupRow.modelData
                    readonly property var pairing: entry.pairing
                    readonly property var reader: entry.reader
                    readonly property string modelId: pairing?.model || reader?.modelId || (entry.managed ? oxygen.jobs.agent.model : "")
                    readonly property string name: {
                        if (pairing?.label) return qsTranslate("Workflow", pairing.label);
                        const known = oxygen.selection.devices.find(item => item.id === modelId);
                        return known?.label || reader?.name || qsTranslate("HomePage", "Kindle");
                    }
                    readonly property string meta: {
                        const firmware = (entry.managed && oxygen.jobs.agent.firmware) || reader?.firmware || pairing?.firmware;
                        const parts = [];
                        if (firmware) parts.push(qsTranslate("HomePage", "Firmware %1").arg(firmware));
                        if (pairing && !pairing.setupComplete) parts.push(qsTr("Setup incomplete"));
                        else if (entry.online) parts.push(pairing || (entry.managed && oxygen.jobs.agent.paired)
                                                         ? qsTr("Paired") : qsTr("Not paired"));
                        if (pairing && page.pairings.some(item => item.id !== pairing.id && item.label === pairing.label))
                            parts.push(qsTranslate("DevicePage", "Pairing ID") + " " + pairing.session.slice(-6).toUpperCase());
                        return parts.join("  ·  ");
                    }
                    readonly property string connection: {
                        if (entry.managed) return qsTranslate("AppView", "SSH over USB");
                        if (!reader) return qsTranslate("DevicePage", "Offline");
                        if (reader.transport === "mtp") return qsTranslate("AppView", "MTP");
                        return reader.path ? qsTranslate("AppView", "File storage") : "USB";
                    }
                    readonly property bool compact: width < 440
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    implicitHeight: Math.max(70, implicitContentHeight + topPadding + bottomPadding)
                    horizontalPadding: 6; verticalPadding: 12
                    hoverEnabled: true; focusPolicy: Qt.StrongFocus
                    enabled: !!pairing || entry.managed || (!page.managing && (!!reader &&
                        (reader.id === oxygen.devices.current.id || (!oxygen.jobs.busy && !oxygen.settingsLocked))))
                    Accessible.name: row.name
                    Accessible.description: [row.meta, row.connection].filter(Boolean).join(", ")
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    onClicked: page.openDevice(entry)
                    background: ControlBackground { targetControl: row; radius: 4 }
                    contentItem: GridLayout {
                        columns: row.compact ? 3 : 4; columnSpacing: 14; rowSpacing: Theme.textGap
                        KindleIcon {
                            Layout.row: 0; Layout.column: 0; Layout.rowSpan: row.compact ? 2 : 1
                            Layout.preferredWidth: 30; Layout.preferredHeight: 42
                            classic: ["K4", "K4B"].includes(row.modelId)
                        }
                        ColumnLayout {
                            Layout.row: 0; Layout.column: 1; Layout.fillWidth: true; Layout.minimumWidth: 0
                            spacing: 3
                            Text {
                                Layout.fillWidth: true
                                text: row.name; textFormat: Text.PlainText
                                font.family: Theme.body; font.pixelSize: Theme.keySize; font.weight: Font.DemiBold
                                color: Theme.ink; wrapMode: Text.Wrap
                            }
                            Text {
                                visible: !!text; Layout.fillWidth: true
                                text: row.meta; textFormat: Text.PlainText
                                font.family: Theme.body; font.pixelSize: Theme.captionSize
                                color: Theme.secondary; wrapMode: Text.Wrap
                            }
                        }
                        Text {
                            Layout.row: row.compact ? 1 : 0; Layout.column: row.compact ? 1 : 2
                            Layout.alignment: row.compact ? Qt.AlignLeft : Qt.AlignRight
                            text: row.connection; color: row.entry.managed ? Theme.success : Theme.secondary
                            font.family: Theme.body; font.pixelSize: Theme.labelSize
                        }
                        Text {
                            Layout.row: 0; Layout.column: row.compact ? 2 : 3; Layout.rowSpan: row.compact ? 2 : 1
                            text: row.enabled ? "›" : ""; color: Theme.secondary
                            font.family: Theme.body; font.pixelSize: Theme.sectionSize; Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
}
