import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

SurfacePage {
    id: page
    title: qsTranslate("Sidebar", "Devices")
    showBack: false
    maxContentWidth: Theme.workspaceWidth

    Pane {
        id: emptySummary
        visible: !oxygen.jobs.pairedDevices.length
        Layout.fillWidth: true
        readonly property bool compact: width < Math.max(560, openApps.implicitWidth + 400)
        implicitHeight: Math.max(110, implicitContentHeight + topPadding + bottomPadding)
        horizontalPadding: Theme.panelInset; verticalPadding: 16
        background: Rectangle { color: Theme.paper; radius: Theme.panelRadius; border.color: Theme.border }
        contentItem: GridLayout {
            columns: emptySummary.compact ? 2 : 3
            columnSpacing: 18; rowSpacing: 12
            KindleIcon { Layout.row: 0; Layout.column: 0 }
            ColumnLayout {
                Layout.row: 0; Layout.column: 1
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: Theme.textGap
                Text {
                    Layout.fillWidth: true
                    text: qsTr("No paired devices")
                    color: Theme.ink; font.family: Theme.display; font.weight: Font.DemiBold
                    font.pixelSize: Theme.sectionSize; wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTranslate("DevicePage", "Kindles you set up with Oxygen appear here.")
                    color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
                    wrapMode: Text.Wrap
                }
            }
            ActionButton {
                id: openApps
                Layout.row: emptySummary.compact ? 1 : 0; Layout.column: emptySummary.compact ? 1 : 2
                Layout.alignment: emptySummary.compact ? Qt.AlignLeft : Qt.AlignRight
                text: qsTr("Open Apps")
                onClicked: oxygen.surface = App.Surface.Home
            }
        }
    }

    Item {
        id: gallery
        visible: oxygen.jobs.pairedDevices.length > 0
        Layout.fillWidth: true; Layout.minimumWidth: 0
        implicitHeight: tiles.implicitHeight

        GridLayout {
            id: tiles
            columns: gallery.width >= 620 ? 2 : 1
            width: columns === 2 && oxygen.jobs.pairedDevices.length === 1
                ? (gallery.width - columnSpacing) / 2 : gallery.width
            columnSpacing: Theme.sectionGap / 2; rowSpacing: Theme.sectionGap / 2
            uniformCellWidths: true; uniformCellHeights: true

            Repeater {
                model: oxygen.jobs.pairedDevices
                delegate: Button {
                    id: tile
                    required property var modelData
                    readonly property string deviceName: qsTranslate("Workflow", modelData.label)
                        || qsTranslate("HomePage", "Kindle")
                    readonly property bool duplicateName: oxygen.jobs.pairedDevices.some(
                        device => device.id !== modelData.id && device.label === modelData.label)
                    readonly property bool agentConnected: oxygen.jobs.agent.connected &&
                        (modelData.id === oxygen.jobs.agent.deviceIdentity || modelData.session === oxygen.jobs.agent.session)
                    readonly property var storage: oxygen.devices.devices.find(
                        device => device.id === modelData.id || device.oxygenSession === modelData.session)
                    readonly property bool online: agentConnected || !!storage
                    readonly property string firmware: (agentConnected && oxygen.jobs.agent.firmware)
                        || storage?.firmware || modelData.firmware || ""
                    readonly property string firmwareText: firmware ? qsTranslate("HomePage", "Firmware %1").arg(firmware) : ""
                    readonly property string pairingText: duplicateName
                        ? qsTranslate("DevicePage", "Pairing ID") + " " + modelData.session.slice(-6).toUpperCase() : ""
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Layout.minimumWidth: 0; Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignLeft | Qt.AlignVCenter
                    implicitHeight: implicitContentHeight + topPadding + bottomPadding
                    horizontalPadding: Theme.panelInset; verticalPadding: 16
                    hoverEnabled: true; focusPolicy: Qt.StrongFocus
                    Accessible.name: deviceName
                    Accessible.description: [firmwareText, status.text, pairingText].filter(Boolean).join(", ")
                    onClicked: oxygen.showPairedDevice(modelData.id)
                    background: ControlBackground {
                        targetControl: tile; radius: Theme.panelRadius
                        baseColor: Theme.paper; hoverColor: Theme.control
                        border.width: 1; border.color: Theme.border
                    }
                    contentItem: RowLayout {
                        spacing: 18
                        KindleIcon { classic: ["K4", "K4B"].includes(tile.modelData.model) }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignTop; Layout.topMargin: Theme.textGap * 2
                            spacing: Theme.textGap
                            Text {
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                                text: tile.deviceName; textFormat: Text.PlainText
                                color: Theme.ink; font.family: Theme.display; font.weight: Font.DemiBold
                                font.pixelSize: Theme.sectionSize; wrapMode: Text.Wrap
                            }
                            Grid {
                                id: metadata
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                                columns: firmwareLabel.visible && firmwareLabel.implicitWidth + connection.implicitWidth
                                    + columnSpacing <= width ? 2 : 1
                                columnSpacing: 10; rowSpacing: Theme.textGap
                                Text {
                                    id: firmwareLabel
                                    visible: text.length > 0
                                    width: Math.min(implicitWidth, metadata.width)
                                    text: tile.firmwareText; textFormat: Text.PlainText
                                    color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
                                    wrapMode: Text.Wrap
                                }
                                RowLayout {
                                    id: connection
                                    width: Math.min(implicitWidth, metadata.width)
                                    spacing: 6
                                    Rectangle {
                                        implicitWidth: 6; implicitHeight: 6; radius: 3
                                        color: tile.online ? Theme.success : Qt.alpha(Theme.secondary, 0.6)
                                    }
                                    Text {
                                        id: status
                                        Layout.fillWidth: true; Layout.minimumWidth: 0
                                        text: tile.online ? qsTr("Connected") : qsTranslate("DevicePage", "Offline")
                                        color: tile.online ? Theme.success : Theme.secondary
                                        font.family: Theme.body; font.pixelSize: Theme.labelSize
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                            Text {
                                Layout.fillWidth: true; Layout.minimumWidth: 0; visible: text.length > 0
                                text: tile.pairingText; textFormat: Text.PlainText
                                color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.captionSize
                                wrapMode: Text.Wrap
                            }
                        }
                        Text {
                            text: "›"; color: Theme.secondary
                            font.family: Theme.body; font.pixelSize: Theme.sectionSize
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
}
