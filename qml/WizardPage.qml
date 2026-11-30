import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root

    readonly property var task: step.instruction
    readonly property var detected: oxygen.devices.current
    readonly property var operation: oxygen.operation.status
    readonly property var step: operation.task
    readonly property bool editingDetails: oxygen.surface === App.Surface.Details
    readonly property bool details: editingDetails || operation.atDeviceStage
    readonly property bool lockedDetails: (!!detected.id || !!oxygen.retainedDevice) && !oxygen.developerMode
    readonly property bool lockedFirmware: lockedDetails && !oxygen.firmwareEntryAllowed
    readonly property bool kindle4: oxygen.selection.kindle4
    readonly property bool failed: !!operation.error
    transitionKey: oxygen.surface + ":" + root.operation.stage + ":" + root.operation.substep + ":" + (task.id || "")
    showBack: root.details || (!root.operation.complete && (root.operation.started || oxygen.developerMode))
    backLabel: qsTr("Back to apps")
    title: root.details ? qsTr("Your Kindle") : root.operation.complete ? qsTr("You’re all set") : root.task.title || ""
    description: root.details
        ? root.lockedDetails ? ""
        : qsTr("Connect your Kindle to detect its details, or enter them below.")
        : root.operation.complete ? qsTr("Your apps are in the Kindle library. Open Oxygen there whenever you want to connect to this computer and install more.")
        : root.task.body || ""

    ColumnLayout {
        visible: root.details
        Layout.fillWidth: true
        spacing: 10
        FormPicker {
            visible: oxygen.devices.devices.length > 1
            enabled: !oxygen.jobs.busy && !oxygen.jobs.agent.connected
            Layout.fillWidth: true; implicitHeight: 46
            model: oxygen.devices.devices
            textRole: "name"; valueRole: "id"
            onActivated: oxygen.devices.select(currentValue)
            Accessible.name: qsTr("Connected Kindle")
        }
        Text { text: qsTr("Kindle model"); font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize; color: Theme.ink }
        FormPicker {
            id: devicePicker
            visible: !root.lockedDetails
            objectName: "devicePicker"
            Layout.fillWidth: true
            model: oxygen.selection.devices; textRole: "label"; valueRole: "id"
            currentValue: oxygen.selection.modelId
            onActivated: oxygen.setDevice(currentValue, oxygen.selection.firmware)
            Accessible.name: qsTr("Kindle model")
        }
        TextField {
            visible: root.lockedDetails
            Layout.fillWidth: true; implicitHeight: 48
            readOnly: true
            text: oxygen.selection.modelIdentified ? oxygen.selection.deviceName : qsTr("Model not identified")
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
            color: Theme.ink; leftPadding: 0
            background: null
            Accessible.name: qsTr("Detected Kindle model")
        }
        Text { text: qsTr("Firmware version"); Layout.topMargin: 14; font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize; color: Theme.ink }
        FormPicker {
            id: firmwarePicker
            objectName: "firmwarePicker"
            visible: root.kindle4 && !root.lockedFirmware
            Layout.fillWidth: true
            model: oxygen.selection.modelId === "K4" ? ["4.0", "4.0.1", "4.1.0", "4.1.1", "4.1.2", "4.1.3", "4.1.4"]
                : ["4.1.0", "4.1.1", "4.1.2", "4.1.3", "4.1.4"]
            currentIndex: model.indexOf(oxygen.selection.firmware)
            displayText: currentIndex < 0 ? qsTr("Choose your firmware version") : currentText
            onActivated: oxygen.setDevice(oxygen.selection.modelId, currentText)
            Accessible.name: qsTr("Firmware version")
        }
        TextField {
            id: firmwareField
            visible: !root.kindle4 || root.lockedFirmware
            readOnly: root.lockedFirmware
            objectName: "firmwareField"
            Layout.fillWidth: true; implicitHeight: 48
            text: oxygen.selection.firmware
            placeholderText: root.lockedFirmware ? qsTr("Waiting for mounted storage") : qsTr("For example, 5.12.2.2")
            color: Theme.ink; placeholderTextColor: Theme.secondary
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize; font.weight: Font.Normal
            leftPadding: root.lockedFirmware ? 0 : 14; rightPadding: 14; selectByMouse: true
            onTextEdited: oxygen.setDevice(root.lockedDetails ? oxygen.selection.modelId : devicePicker.currentValue, text)
            background: Rectangle { color: root.lockedFirmware ? "transparent" : Theme.control; radius: Theme.radius; border.width: !root.lockedFirmware && (firmwareField.activeFocus || (!oxygen.selection.firmwareValid && oxygen.selection.firmware.length > 0)) ? 2 : 0; border.color: oxygen.selection.firmwareValid ? Theme.ink : Theme.error }
            Accessible.name: qsTr("Firmware version")
        }
        Text {
            visible: !root.lockedFirmware
            text: root.kindle4 ? qsTr("Find the firmware version at the bottom of your Kindle’s Settings screen. Setup requires 4.1.4.")
                : qsTr("Find these in Settings → Device Options → Device Info.")
            Layout.fillWidth: true; Layout.topMargin: 2
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
            color: Theme.secondary; wrapMode: Text.WordWrap
        }
        Text {
            visible: oxygen.selection.modelId.length > 0 && oxygen.selection.firmware.length > 0
            text: oxygen.selection.compatible ? qsTr("This Kindle is ready to set up.") : oxygen.compatibilityDetail
            Layout.fillWidth: true; Layout.topMargin: 18
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
            color: oxygen.selection.compatible ? Theme.ink : Theme.error; wrapMode: Text.WordWrap; lineHeight: 1.4
        }
    }

    TextEdit {
        visible: !root.details && text.length > 0
        Layout.fillWidth: true
        text: root.task.deviceText || ""
        readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
        font.family: text.startsWith(";") || text.indexOf("/") >= 0 ? Theme.monospace : Theme.body
        font.pixelSize: Theme.bodySize; color: Theme.ink
        Accessible.name: qsTr("On your Kindle: %1").arg(text)
    }
    ActionButton {
        visible: !root.details && (!!root.task.actionSurface)
        text: root.task.actionLabel
        onClicked: oxygen.openSurface(root.task.actionSurface)
    }

    ColumnLayout {
        visible: !root.details && root.step.automatic
        Layout.fillWidth: true
        spacing: 16
        RowLayout {
            Layout.fillWidth: true; spacing: 12
            ActivityIndicator {
                visible: !root.operation.canRetry && (!root.operation.canAdvance || oxygen.jobs.filler.busy)
                Layout.alignment: Qt.AlignTop
            }
            Text {
                Layout.fillWidth: true
                text: root.operation.summary || oxygen.jobs.progress.message || qsTr("Connect your Kindle to continue.")
                font.family: Theme.body; font.pixelSize: Theme.bodySize
                color: root.failed ? Theme.error : Theme.ink
                wrapMode: Text.WordWrap; lineHeight: 1.4
            }
        }
        TransferProgress {
            Layout.fillWidth: true
            visible: creatingFiller || root.operation.busy
            uploading: root.step.uploading
        }
        RowLayout {
            visible: root.operation.canRetry || root.operation.canStop
            spacing: 12
            ActionButton {
                visible: root.operation.canRetry
                text: qsTr("Try again"); primary: true
                onClicked: oxygen.operation.retry()
            }
            ActionButton {
                visible: root.operation.canStop
                text: oxygen.jobs.filler.cancelling ? qsTr("Stopping…") : qsTr("Stop")
                enabled: !oxygen.jobs.filler.cancelling
                onClicked: oxygen.operation.stop()
            }
            ActionButton { visible: root.failed; text: qsTr("View logs"); quiet: true; onClicked: oxygen.surface = App.Surface.Logs }
        }
    }

    ActionButton {
        objectName: "continueButton"
        readonly property bool returnsHome: root.editingDetails || root.operation.complete
        visible: returnsHome || !root.step.autoAdvance || oxygen.developerMode
        text: root.editingDetails ? qsTr("Done") : root.operation.complete ? qsTr("Back to apps") : oxygen.developerMode ? qsTr("Next") : root.task.buttonLabel || qsTr("Continue")
        primary: true
        enabled: returnsHome || oxygen.developerMode || root.operation.canAdvance
        onClicked: {
            if (returnsHome) oxygen.surface = App.Surface.Home;
            else oxygen.operation.next();
        }
    }
    ColumnLayout {
        visible: !root.details && !!root.task.help && !root.operation.complete
        Layout.fillWidth: true
        spacing: 12
        ActionButton {
            id: helpToggle
            text: checked ? qsTr("Hide help") : qsTr("Need help?")
            quiet: true; checkable: true
        }
        Text {
            visible: helpToggle.checked
            text: root.task.help || ""
            Layout.fillWidth: true
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
            color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.35
        }
    }

    onTransitionKeyChanged: if (helpToggle) helpToggle.checked = false
}
