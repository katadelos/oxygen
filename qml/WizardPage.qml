import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

SurfacePage {
    id: root

    readonly property var operation: oxygen.operation.status
    readonly property var step: operation.task
    readonly property var task: step.instruction
    readonly property string taskId: task.id
    readonly property var detected: oxygen.devices.current
    readonly property var observed: oxygen.devices.devices.find(reader => reader.id === detected.id)
        || (oxygen.devices.devices.length === 1 ? oxygen.devices.devices[0] : null)
    readonly property var mismatch: operation.mismatch
    readonly property bool editingDetails: oxygen.surface === App.Surface.Details
    readonly property bool details: editingDetails || operation.atDeviceStage
    readonly property bool lockedModel: (!!detected.id || !!oxygen.retainedDevice) && !oxygen.developerMode
    readonly property bool lockedFirmware: lockedModel && !oxygen.firmwareEntryAllowed
    readonly property bool kindle4: oxygen.selection.kindle4
    readonly property bool failed: !!operation.error
    readonly property bool wrongDevice: failed && !!mismatch.selectedModel
    readonly property bool waiting: operation.canStop && !operation.busy
    readonly property bool sameConnection: wrongDevice && !!observed && detected.storageReady
        && detected.model === mismatch.selectedModel && detected.firmware === mismatch.selectedFirmware
    readonly property string comparedModel: observed ? observed.modelId || "" : mismatch.connectedModel
    readonly property string comparedFirmware: observed ? observed.firmware || "" : mismatch.connectedFirmware
    readonly property bool comparedFirmwareEntered: observed ? !!observed.firmwareFromSettings : mismatch.connectedFirmwareEntered
    readonly property bool identifying: !!observed && (!comparedModel || comparedModel === "UNKNOWN"
        || (comparedModel === mismatch.selectedModel && comparedFirmware === mismatch.selectedFirmware && !detected.storageReady))

    readonly property string recoveryTitle: {
        if (!wrongDevice) return "";
        if (!observed) return qsTr("Reconnect the selected Kindle");
        if (sameConnection) return qsTr("The model and firmware match");
        if (identifying) return qsTr("Waiting for Kindle storage");
        if (comparedModel !== mismatch.selectedModel) return qsTr("A different Kindle is connected");
        return comparedFirmware ? qsTr("The firmware version is different") : qsTr("The firmware version is missing");
    }
    readonly property string recoveryInstruction: {
        if (!wrongDevice) return "";
        const message = sameConnection ? qsTr("Check the connection to continue setup.")
            : identifying ? qsTr("Make the Kindle’s storage available, then check the connection.")
            : oxygen.operation.canReviewFirmware ? qsTr("Review the firmware version before continuing setup.")
            : qsTr("Reconnect the Kindle selected for setup, then check the connection.");
        const apps = oxygen.selection.tools.filter(app => app.selected);
        if (apps.length === 1) return message + " " + qsTr("%1 stays selected.").arg(apps[0].name);
        return apps.length > 1 ? message + " " + qsTr("Your apps stay selected.") : message;
    }
    readonly property string statusMessage: operation.busy && oxygen.jobs.progress.message
        ? oxygen.jobs.progress.message : operation.summary || task.body || ""
    readonly property string announcement: details ? "" : wrongDevice ? recoveryTitle + ". " + recoveryInstruction
        : failed || operation.canRetry || waiting ? statusMessage : title
    property string announced: ""
    function announceStatus() {
        if (!visible || !announcement || announcement === announced) return;
        announced = announcement;
        root.Accessible.announce(announcement);
    }
    onAnnouncementChanged: Qt.callLater(announceStatus)
    onTaskIdChanged: if (helpToggle) helpToggle.checked = false
    function modelName(model) {
        const device = oxygen.selection.devices.find(reader => reader.id === model);
        return device?.label || qsTr("Model not identified");
    }
    function firmwareText(version, entered) {
        if (!version) return qsTr("Firmware not reported");
        return entered ? qsTr("Firmware %1 (entered)").arg(version)
            : qsTranslate("HomePage", "Firmware %1").arg(version);
    }

    maxContentWidth: 840
    showBack: details || (!operation.complete && (operation.started || oxygen.developerMode))
    backLabel: qsTr("Back to apps")
    title: details ? qsTr("Your Kindle") : operation.complete ? qsTr("You’re all set") : task.title || ""
    description: details && !lockedModel ? qsTr("Connect your Kindle to detect its details, or enter them below.") : ""

    ColumnLayout {
        visible: root.details
        Layout.fillWidth: true
        Layout.maximumWidth: 680
        spacing: 16

        FormPicker {
            visible: oxygen.devices.devices.length > 1
            enabled: !oxygen.jobs.busy && !oxygen.jobs.agent.connected
            Layout.fillWidth: true
            model: oxygen.devices.devices
            textRole: "name"; valueRole: "id"
            currentValue: root.detected.id
            onActivated: oxygen.devices.select(currentValue)
            Accessible.name: qsTr("Connected Kindle")
        }
        DeviceFacts {
            visible: root.lockedModel
            Layout.fillWidth: true
            readonly property string modelName: oxygen.selection.modelIdentified ? oxygen.selection.deviceName : qsTr("Model not identified")
            facts: root.lockedFirmware
                ? [{label: qsTranslate("DevicePage", "Model"), value: modelName},
                   {label: qsTranslate("DevicePage", "Firmware"), value: oxygen.selection.firmware || root.detected.enteredFirmware,
                    detail: !oxygen.selection.firmware && root.detected.enteredFirmware
                        ? qsTranslate("DevicePage", "Entered from Device Info") : ""}]
                : [{label: qsTranslate("DevicePage", "Model"), value: modelName}]
        }
        ColumnLayout {
            visible: !root.lockedModel
            Layout.fillWidth: true; spacing: 7
            FieldLabel { text: qsTr("Kindle model") }
            FormPicker {
                id: devicePicker
                objectName: "devicePicker"
                Layout.fillWidth: true
                model: oxygen.selection.devices; textRole: "label"; valueRole: "id"
                currentValue: oxygen.selection.modelId
                onActivated: oxygen.setDevice(currentValue, oxygen.selection.firmware)
                Accessible.name: qsTr("Kindle model")
            }
        }
        ColumnLayout {
            visible: !root.lockedFirmware
            Layout.fillWidth: true; spacing: 7
            FieldLabel { text: qsTr("Firmware version") }
            Kindle4FirmwarePicker {
                visible: root.kindle4
                Layout.fillWidth: true
            }
            TextField {
                id: firmwareField
                visible: !root.kindle4
                objectName: "firmwareField"
                Layout.fillWidth: true; implicitHeight: Theme.controlHeight
                text: oxygen.selection.firmware
                placeholderText: qsTr("For example, 5.12.2.2")
                color: Theme.ink; placeholderTextColor: Theme.secondary
                font.family: Theme.body; font.pixelSize: Theme.bodySize
                leftPadding: 13; rightPadding: 13; selectByMouse: true
                onTextEdited: oxygen.setDevice(oxygen.selection.modelId, text)
                background: Rectangle {
                    color: Theme.paper; radius: Theme.radius
                    border.color: firmwareField.activeFocus ? Theme.accent
                        : firmwareField.text && !oxygen.selection.firmwareValid ? Theme.error : Theme.controlBorder
                    border.width: firmwareField.activeFocus ? 2 : 1
                }
                Accessible.name: qsTr("Firmware version")
            }
            InstructionText {
                text: root.kindle4 ? qsTr("Find the firmware version at the bottom of your Kindle’s Settings screen. Setup requires 4.1.4.")
                    : qsTr("Find these in Settings → Device Options → Device Info.")
                font.pixelSize: Theme.captionSize
            }
        }
        InstructionText {
            visible: !!oxygen.selection.modelId && (!!oxygen.selection.firmware || oxygen.setupUnavailableForModel)
            text: oxygen.selection.compatible ? qsTr("This Kindle is ready to set up.") : oxygen.compatibilityDetail
            color: oxygen.selection.compatible ? Theme.ink : Theme.error
        }
        ActionButton {
            text: root.editingDetails ? qsTr("Done") : oxygen.developerMode ? qsTr("Next") : qsTr("Continue")
            primary: true; enabled: root.editingDetails || oxygen.developerMode || root.operation.canAdvance
            onClicked: {
                if (root.editingDetails) oxygen.surface = App.Surface.Home;
                else oxygen.operation.next();
            }
        }
    }

    ColumnLayout {
        visible: !root.details && !root.operation.complete
        Layout.fillWidth: true; spacing: 18

        RowLayout {
            visible: root.wrongDevice
            Layout.fillWidth: true; spacing: 10
            Rectangle {
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 20; implicitHeight: 20; radius: width / 2
                color: "transparent"; border.width: 1.5
                border.color: root.sameConnection ? Theme.success : Theme.error
                Text {
                    anchors.centerIn: parent
                    text: root.sameConnection ? "✓" : "!"; color: parent.border.color
                    font.family: Theme.body; font.pixelSize: 13; font.weight: Font.DemiBold
                }
                Accessible.ignored: true
            }
            InstructionText {
                text: root.recoveryTitle; color: Theme.ink
                font.pixelSize: Theme.sectionSize; font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
        }
        RowLayout {
            visible: message.text.length > 0
            Layout.fillWidth: true; spacing: 10
            ActivityIndicator {
                visible: root.waiting && !root.wrongDevice
                Layout.alignment: Qt.AlignTop
            }
            InstructionText {
                id: message
                text: root.wrongDevice ? root.recoveryInstruction : root.statusMessage
                color: root.failed && !root.wrongDevice ? Theme.error : Theme.secondary
            }
        }
        DeviceFacts {
            visible: root.wrongDevice
            Layout.fillWidth: true
            facts: visible ? [
                {label: qsTr("Selected for setup"), value: root.modelName(root.mismatch.selectedModel),
                    detail: root.firmwareText(root.mismatch.selectedFirmware, root.mismatch.selectedFirmwareEntered)},
                {label: root.observed ? qsTr("Connected by USB") : qsTr("At the last check"),
                    value: root.modelName(root.comparedModel), detail: root.firmwareText(root.comparedFirmware, root.comparedFirmwareEntered)}
            ] : []
        }
        TextEdit {
            visible: !root.operation.canRetry && !root.waiting && text.length > 0
            Layout.fillWidth: true
            text: root.task.deviceText || ""
            readOnly: true; selectByMouse: true; wrapMode: TextEdit.Wrap
            font.family: text.startsWith(";") || text.indexOf("/") >= 0 ? Theme.monospace : Theme.body
            font.pixelSize: Theme.bodySize; color: Theme.ink
            Accessible.name: qsTr("On your Kindle: %1").arg(text)
        }
        ActionButton {
            visible: !root.operation.canRetry && !root.waiting && !!root.task.actionSurface
            text: root.task.actionLabel
            onClicked: oxygen.openSurface(root.task.actionSurface)
        }
        TransferProgress {
            visible: root.step.automatic && (creatingFiller || root.operation.busy)
            Layout.fillWidth: true
            uploading: root.step.uploading
            taskName: creatingFiller ? qsTranslate("FillerProgress", "Filler file progress") : root.task.title
        }
        Flow {
            visible: root.operation.canRetry || root.operation.canStop
            Layout.fillWidth: true
            spacing: 10
            ActionButton {
                visible: root.wrongDevice && oxygen.operation.canReviewFirmware
                primary: true; text: qsTr("Review firmware")
                onClicked: if (oxygen.operation.reviewFirmware()) oxygen.surface = App.Surface.Home
            }
            ActionButton {
                visible: root.operation.canRetry; primary: !oxygen.operation.canReviewFirmware
                text: root.wrongDevice ? qsTr("Check connection") : qsTr("Try again")
                onClicked: oxygen.operation.retry()
            }
            ActionButton {
                visible: root.operation.canStop
                text: oxygen.jobs.filler.cancelling ? qsTr("Stopping…") : qsTr("Stop")
                enabled: !oxygen.jobs.filler.cancelling
                onClicked: oxygen.operation.stop()
            }
            ActionButton {
                visible: root.failed; text: qsTr("View logs"); quiet: true
                onClicked: oxygen.surface = App.Surface.Logs
            }
        }
        ActionButton {
            objectName: "continueButton"
            visible: !root.operation.canRetry && (!root.step.autoAdvance || oxygen.developerMode)
            text: oxygen.developerMode ? qsTr("Next") : root.task.buttonLabel || qsTr("Continue")
            primary: true
            enabled: oxygen.developerMode || root.operation.canAdvance
            onClicked: oxygen.operation.next()
        }
        ColumnLayout {
            visible: !root.operation.canRetry && !root.waiting && !!root.task.help
            Layout.fillWidth: true; spacing: 8
            ActionButton {
                id: helpToggle
                text: checked ? qsTr("Hide help") : qsTr("Need help?")
                quiet: true; checkable: true
            }
            InstructionText { visible: helpToggle.checked; text: root.task.help || "" }
        }
    }

    ColumnLayout {
        visible: !root.details && root.operation.complete
        Layout.fillWidth: true; Layout.maximumWidth: 680; spacing: 18
        InstructionText {
            text: qsTr("Your apps are in the Kindle library. Open Oxygen there whenever you want to connect to this computer and install more.")
        }
        ActionButton {
            text: qsTr("Back to apps"); primary: true
            onClicked: oxygen.surface = App.Surface.Home
        }
    }

    component InstructionText: Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.2
    }
    component FieldLabel: Text {
        Layout.fillWidth: true
        font.family: Theme.body; font.weight: Font.Medium; font.pixelSize: Theme.labelSize
        color: Theme.ink; wrapMode: Text.WordWrap
    }
}
