import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: editor
    readonly property string savedVersion: oxygen.devices.current.enteredFirmware
    readonly property string deviceId: oxygen.devices.current.id
    readonly property string connection: oxygen.devices.current.connection
    property bool revising: false
    readonly property bool editing: revising || !savedVersion
    property string feedback: ""
    spacing: Theme.textGap

    function resetDraft() {
        revising = false;
        feedback = "";
        if (versionField) versionField.clear();
    }
    function save() {
        const version = versionField.text.trim();
        feedback = oxygen.devices.mtpFirmwareError(version);
        if (feedback) {
            versionField.forceActiveFocus();
        } else if (oxygen.devices.confirmMtpFirmware(version)) {
            resetDraft();
            editButton.forceActiveFocus();
        }
    }
    onDeviceIdChanged: resetDraft()
    onConnectionChanged: resetDraft()
    onVisibleChanged: if (!visible) resetDraft()

    Text {
        id: instruction
        visible: editor.editing
        Layout.fillWidth: true; Layout.minimumWidth: 0
        text: qsTr("Enter the firmware version shown in Settings → Device Options → Device Info on your Kindle.")
        textFormat: Text.PlainText; wrapMode: Text.Wrap
        font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary
    }
    Flow {
        visible: editor.editing
        Layout.fillWidth: true; Layout.minimumWidth: 0
        spacing: 6
        TextField {
            id: versionField
            objectName: "mtpFirmwareField"
            width: Math.min(parent.width, 155); height: 34
            placeholderText: qsTranslate("WizardPage", "Firmware version")
            font.family: Theme.body; font.pixelSize: Theme.labelSize
            leftPadding: 9; rightPadding: 9; selectByMouse: true
            color: Theme.ink; placeholderTextColor: Theme.secondary
            Accessible.name: placeholderText
            Accessible.description: editor.feedback || instruction.text
            onTextEdited: editor.feedback = ""
            onAccepted: editor.save()
            Keys.onEscapePressed: if (editor.revising) {
                editor.resetDraft();
                editButton.forceActiveFocus();
            }
            background: Rectangle {
                color: Theme.paper; radius: Theme.radius
                border.color: editor.feedback ? Theme.error : versionField.activeFocus ? Theme.accent : Theme.controlBorder
                border.width: versionField.activeFocus ? 2 : 1
            }
        }
        ActionButton {
            objectName: "saveMtpFirmwareButton"
            text: qsTr("Save version"); implicitHeight: 34
            onClicked: editor.save()
        }
        ActionButton {
            visible: editor.revising
            text: qsTranslate("DevicePage", "Cancel"); quiet: true; implicitHeight: 34
            onClicked: {
                editor.resetDraft();
                editButton.forceActiveFocus();
            }
        }
    }
    Text {
        visible: !!editor.feedback
        Layout.fillWidth: true; Layout.minimumWidth: 0
        text: editor.feedback; textFormat: Text.PlainText; wrapMode: Text.Wrap
        font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.error
        Accessible.role: Accessible.AlertMessage
    }
    Flow {
        visible: !editor.editing
        Layout.fillWidth: true; Layout.minimumWidth: 0
        spacing: 6
        Text {
            height: editButton.height; verticalAlignment: Text.AlignVCenter
            text: qsTranslate("WizardPage", "Firmware %1 (entered)").arg(editor.savedVersion)
            textFormat: Text.PlainText
            font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary
        }
        ActionButton {
            id: editButton
            objectName: "editMtpFirmwareButton"
            text: qsTr("Edit"); quiet: true; implicitHeight: 30
            Accessible.name: qsTr("Edit firmware version")
            onClicked: {
                editor.revising = true;
                versionField.text = editor.savedVersion;
                versionField.forceActiveFocus();
                versionField.selectAll();
            }
        }
    }
    Text {
        visible: !editor.editing && !!text
        Layout.fillWidth: true; Layout.minimumWidth: 0
        text: oxygen.compatibilityDetail
        textFormat: Text.PlainText; wrapMode: Text.Wrap
        font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary
    }
}
