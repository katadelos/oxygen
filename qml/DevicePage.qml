import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

SurfacePage {
    id: page
    readonly property bool saved: oxygen.surface === App.Surface.PairedDevice
    readonly property var entry: oxygen.deviceEntries.find(item =>
        saved ? item.pairing?.id === oxygen.pairedDevice.id : item.current)
    readonly property var pairing: entry?.pairing
    readonly property bool hasDevice: saved ? !!pairing?.id : oxygen.deviceConnected
    readonly property string deviceName: saved
        ? qsTranslate("Workflow", pairing?.label || "") || qsTranslate("HomePage", "Kindle")
        : oxygen.connectedDeviceName || qsTranslate("HomePage", "Kindle")
    readonly property bool agentConnected: !!entry?.managed
    readonly property bool storageConnected: !!entry?.readerId
    readonly property bool showDisconnect: agentConnected && oxygen.jobs.agent.setupComplete && !oxygen.operation.status.running
    readonly property bool pairedForManagement: !!pairing?.setupComplete
    readonly property bool chooseDevice: !saved && !agentConnected && oxygen.devices.count > 1
    readonly property bool enterMtpFirmware: !saved && !agentConnected && !oxygen.settingsLocked
        && oxygen.devices.mtpFirmwareEntryAllowed
    readonly property var details: {
        if (!entry) return [];
        const rows = [{label: qsTr("Connection"), value: entry.connection}];
        if (!enterMtpFirmware) rows.unshift({label: qsTr("Firmware"), value: entry.firmware,
            detail: entry.firmwareEntered ? qsTr("Entered from Device Info") : ""});
        if (!saved && !oxygen.settingsLocked && oxygen.setupUnavailableForModel)
            rows.push({label: qsTr("Setup"), value: qsTranslate("Main", "Setup unavailable")});
        if (agentConnected) {
            rows.push({label: "Gold", value: oxygen.jobs.agent.goldVersion},
                      {label: "Oxide", value: oxygen.jobs.agent.oxideVersion});
        }
        if (pairing?.id) {
            rows.push({label: qsTr("Pairing ID"), value: pairing.session?.slice(-6).toUpperCase(), identifier: true});
            if (!pairing.setupComplete) rows.push({label: qsTr("Setup"), value: qsTr("Incomplete")});
        }
        return rows;
    }
    title: hasDevice ? deviceName : qsTr("About device")
    description: saved || hasDevice || chooseDevice ? "" : qsTr("Connect your Kindle to see its details.")
    maxContentWidth: Theme.workspaceWidth
    DevicePicker {
        visible: page.chooseDevice
        enabled: !oxygen.jobs.busy && !oxygen.operation.status.running
        Layout.fillWidth: true
    }
    MtpFirmwareEditor {
        visible: page.enterMtpFirmware
        Layout.fillWidth: true; Layout.minimumWidth: 0
    }
    ColumnLayout {
        visible: page.hasDevice
        Layout.fillWidth: true; Layout.minimumWidth: 0
        spacing: 0
        DeviceFacts {
            Layout.fillWidth: true
            Layout.leftMargin: -Theme.panelInset; Layout.rightMargin: -Theme.panelInset
            background: null
            facts: page.details
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
        ItemDelegate {
            id: wifiLink
            objectName: "wifiNetworksButton"
            visible: page.saved || page.agentConnected || page.pairedForManagement
            enabled: page.agentConnected && oxygen.jobs.agent.verified && !!oxygen.jobs.agent.session
            Layout.fillWidth: true; Layout.minimumWidth: 0
            implicitHeight: Math.max(Theme.rowHeight, implicitContentHeight + topPadding + bottomPadding)
            horizontalPadding: 0; verticalPadding: 14
            hoverEnabled: true; focusPolicy: Qt.StrongFocus
            text: qsTr("Wi-Fi networks")
            Accessible.description: enabled ? "" : wifiHint.text
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            background: ControlBackground { targetControl: wifiLink; radius: 4 }
            contentItem: RowLayout {
                spacing: 12
                ColumnLayout {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    spacing: Theme.textGap
                    Text {
                        Layout.fillWidth: true
                        text: wifiLink.text; color: Theme.ink; font.family: Theme.body
                        font.pixelSize: Theme.keySize; font.weight: Font.Medium; wrapMode: Text.Wrap
                    }
                    Text {
                        id: wifiHint
                        Layout.fillWidth: true; visible: !wifiLink.enabled
                        text: qsTr("Connect this Kindle over SSH to manage its networks.")
                        color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
                        wrapMode: Text.Wrap
                    }
                }
                Text {
                    visible: wifiLink.enabled; text: "›"; color: Theme.secondary
                    font.family: Theme.body; font.pixelSize: Theme.sectionSize; Accessible.ignored: true
                }
            }
            onClicked: oxygen.surface = App.Surface.Wifi
        }
        Rectangle { visible: wifiLink.visible; Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
    }
    Text {
        visible: page.storageConnected && !page.agentConnected && page.pairedForManagement
        Layout.fillWidth: true
        text: qsTr("Open Oxygen on your Kindle to read its installed Gold and Oxide versions.")
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: Theme.secondary; wrapMode: Text.WordWrap
    }
    Flow {
        visible: page.showDisconnect || !!page.pairing?.id
        Layout.fillWidth: true; spacing: 10
        ActionButton {
            objectName: "disconnectDeviceButton"
            visible: page.showDisconnect; enabled: !oxygen.jobs.busy
            text: qsTr("Disconnect")
            onClicked: oxygen.operation.disconnect()
        }
        ActionButton {
            id: forgetButton
            objectName: "forgetDeviceButton"
            visible: !!page.pairing?.id
            enabled: oxygen.operation.canForgetDevice
            text: qsTr("Forget device"); quiet: true
            onClicked: {
                forgetDialog.deviceId = page.pairing.id;
                forgetDialog.deviceName = page.deviceName;
                forgetDialog.openFrom(forgetButton);
            }
        }
    }
    Text {
        visible: !!page.pairing?.id && text.length > 0
        Layout.fillWidth: true
        text: oxygen.operation.pairingError
        font.family: Theme.body; font.pixelSize: Theme.captionSize
        color: Theme.error; wrapMode: Text.WordWrap
    }
    ConfirmDialog {
        id: forgetDialog
        property string deviceId
        property string deviceName
        title: qsTr("Forget %1?").arg(deviceName)
        message: qsTr("You’ll need to pair this Kindle again to manage its apps from this computer.")
        confirmText: qsTr("Forget device")
        confirmEnabled: oxygen.operation.canForgetDevice
        onAccepted: oxygen.operation.forgetDevice(deviceId)
    }
}
