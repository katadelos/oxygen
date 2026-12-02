import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

SurfacePage {
    id: page
    readonly property bool saved: oxygen.surface === App.Surface.PairedDevice
    readonly property var device: oxygen.pairedDevice
    readonly property bool hasDevice: saved ? !!device.id : oxygen.deviceConnected
    readonly property string deviceName: saved
        ? qsTranslate("Workflow", device.label || "") || qsTranslate("HomePage", "Kindle") : oxygen.connectedDeviceName || qsTranslate("HomePage", "Kindle")
    function matchesSavedDevice(id, session) {
        return !!device.id && (device.id === id || (!!device.session && device.session === session));
    }
    readonly property bool agentConnected: oxygen.jobs.agent.connected &&
        (!saved || matchesSavedDevice(oxygen.jobs.agent.deviceIdentity, oxygen.jobs.agent.session))
    readonly property bool currentStorage: oxygen.devices.current.present &&
        (!saved || matchesSavedDevice(oxygen.devices.current.id, oxygen.devices.current.session))
    readonly property var savedStorage: saved && device.id
        ? oxygen.devices.devices.find(reader => matchesSavedDevice(reader.id, reader.oxygenSession)) : null
    readonly property bool storageConnected: currentStorage || !!savedStorage
    readonly property bool pairedForManagement: saved ? !!device.setupComplete
        : oxygen.jobs.pairedDevices.some(record => record.setupComplete &&
            (record.id === oxygen.devices.current.id || (!!oxygen.devices.current.session && record.session === oxygen.devices.current.session)))
    readonly property bool chooseDevice: !saved && !agentConnected && oxygen.devices.devices.length > 1
    readonly property bool enterMtpFirmware: !saved && !agentConnected && !oxygen.settingsLocked
        && oxygen.devices.mtpFirmwareEntryAllowed
    readonly property var details: {
        if (saved ? !device.id : !hasDevice) return [];
        const reported = (agentConnected && oxygen.jobs.agent.firmware) || (currentStorage && oxygen.devices.current.firmware)
            || savedStorage?.firmware;
        const entered = currentStorage && oxygen.devices.current.enteredFirmware;
        const firmware = reported || entered || (saved && device.firmware);
        const channel = agentConnected ? qsTranslate("AppView", "SSH over USB")
            : currentStorage && !oxygen.jobs.agent.connected ? oxygen.connectionChannel : storageConnected ? "USB" : qsTr("Offline");
        const rows = [{label: qsTr("Connection"), value: channel}];
        if (!enterMtpFirmware) rows.unshift({label: qsTr("Firmware"), value: firmware,
            detail: !reported && entered ? qsTr("Entered from Device Info") : ""});
        if (!saved) rows.unshift({label: qsTr("Model"), value: deviceName});
        if (!saved && !oxygen.settingsLocked && oxygen.setupUnavailableForModel)
            rows.push({label: qsTr("Setup"), value: qsTranslate("Main", "Setup unavailable")});
        if (agentConnected) {
            rows.push({label: "Gold", value: oxygen.jobs.agent.goldVersion},
                      {label: "Oxide", value: oxygen.jobs.agent.oxideVersion});
        }
        if (saved) {
            rows.push({label: qsTr("Pairing ID"), value: device.session.slice(-6).toUpperCase(), identifier: true});
            if (!device.setupComplete) rows.push({label: qsTr("Setup"), value: qsTr("Incomplete")});
        }
        return rows;
    }
    title: saved ? deviceName : qsTr("About device")
    description: saved || hasDevice || chooseDevice ? "" : qsTr("Connect your Kindle to see its details.")
    maxContentWidth: Theme.workspaceWidth
    headerAction: (saved ? hasDevice : agentConnected && oxygen.jobs.agent.setupComplete && !oxygen.operation.status.running)
        ? deviceAction : null

    Component {
        id: deviceAction
        ActionButton {
            id: deviceButton
            objectName: page.saved ? "forgetDeviceButton" : "disconnectDeviceButton"
            text: page.saved ? qsTr("Forget device") : qsTr("Disconnect")
            enabled: page.saved ? oxygen.operation.canForgetDevice : !oxygen.jobs.busy
            implicitHeight: 34; horizontalPadding: 14
            onClicked: {
                if (page.saved) {
                    forgetDialog.deviceId = page.device.id;
                    forgetDialog.deviceName = page.deviceName;
                    forgetDialog.openFrom(deviceButton);
                } else {
                    oxygen.operation.disconnect();
                }
            }
        }
    }
    FormPicker {
        visible: page.chooseDevice
        enabled: !oxygen.jobs.busy && !oxygen.operation.status.running
        Layout.fillWidth: true
        model: oxygen.devices.devices.map(reader => {
            const known = reader.modelId && oxygen.selection.devices.find(entry => entry.id === reader.modelId);
            return {id: reader.id, label: known?.label || reader.name || qsTranslate("HomePage", "Kindle")};
        })
        textRole: "label"; valueRole: "id"
        currentValue: oxygen.devices.current.id
        displayText: currentIndex < 0 ? qsTranslate("HomePage", "Choose a connected Kindle") : currentText
        onActivated: oxygen.devices.select(currentValue)
        Accessible.name: qsTranslate("HomePage", "Connected Kindle")
    }
    DeviceFacts {
        visible: page.hasDevice
        Layout.fillWidth: true
        facts: page.details
    }
    MtpFirmwareEditor {
        visible: page.enterMtpFirmware
        Layout.fillWidth: true; Layout.minimumWidth: 0
    }
    ItemDelegate {
        id: wifiLink
        objectName: "wifiNetworksButton"
        visible: page.saved || page.agentConnected || page.pairedForManagement
        enabled: page.agentConnected && oxygen.jobs.agent.verified && !!oxygen.jobs.agent.session
        Layout.fillWidth: true
        implicitHeight: Math.max(Theme.rowHeight, contentItem.implicitHeight + 24)
        horizontalPadding: Theme.panelInset; verticalPadding: 12
        hoverEnabled: true; focusPolicy: Qt.StrongFocus
        text: qsTr("Wi-Fi networks")
        Accessible.description: enabled ? "" : wifiHint.text
        background: ControlBackground {
            targetControl: wifiLink; radius: Theme.panelRadius
            baseColor: Theme.paper; hoverColor: Theme.control; border.width: 1; border.color: Theme.border
        }
        contentItem: RowLayout {
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true; spacing: Theme.textGap
                Text {
                    text: wifiLink.text; color: Theme.ink; font.family: Theme.body
                    font.pixelSize: Theme.keySize; font.weight: Font.Medium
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
    Text {
        visible: page.storageConnected && !page.agentConnected && page.pairedForManagement
        Layout.fillWidth: true
        text: qsTr("Open Oxygen on your Kindle to read its installed Gold and Oxide versions.")
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: Theme.secondary; wrapMode: Text.WordWrap
    }
    Text {
        visible: page.saved && text.length > 0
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
