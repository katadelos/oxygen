import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    title: qsTr("Settings")

    readonly property var selectedChoice: methodPicker.model[methodPicker.currentIndex] || ({})
    onVisibleChanged: if (!visible) {
        advanced.checked = false;
        bundleUrlField.text = oxygen.preferences.bundleUrl;
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 24
        Text {
            text: qsTr("Language")
            Layout.fillWidth: true
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
            color: Theme.ink
        }
        ActionButton { text: oxygen.preferences.languageName; onClicked: oxygen.preferences.showLanguageSelection() }
    }
    ActionButton {
        id: advanced
        text: checked ? qsTr("Advanced ⌃") : qsTr("Advanced ⌄")
        quiet: true; checkable: true
        Accessible.name: qsTr("Advanced settings")
    }
    ColumnLayout {
        visible: advanced.checked
        Layout.fillWidth: true
        spacing: 28
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: qsTr("Unlock method")
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
                color: Theme.ink
            }
            FormPicker {
                id: methodPicker
                Layout.fillWidth: true
                model: oxygen.selection.methods; textRole: "name"; valueRole: "id"
                enabled: !oxygen.settingsLocked && model.length > 1
                currentValue: oxygen.selection.selectedMethod
                displayText: oxygen.selection.selectedMethod ? currentText : oxygen.selection.methodName ? qsTr("Automatic · %1").arg(oxygen.selection.methodName) : qsTr("Automatic")
                onActivated: oxygen.setSelectedMethod(currentValue)
                Accessible.name: qsTr("Unlock method")
            }
            Text {
                visible: oxygen.settingsLocked
                text: qsTr("Setup options are fixed once installation has started.")
                Layout.fillWidth: true
                font.family: Theme.body; font.pixelSize: Theme.captionSize
                color: Theme.secondary; wrapMode: Text.WordWrap
            }
            Text {
                visible: text.length > 0 && (!!oxygen.selection.selectedMethod || !oxygen.selection.methodName)
                text: root.selectedChoice.detail || ""
                Layout.fillWidth: true
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
                color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.35
            }
            Text {
                visible: !!root.selectedChoice.resetsDevice
                text: qsTr("This method resets the Kindle and removes its books and settings.")
                Layout.fillWidth: true
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
                color: Theme.error; wrapMode: Text.WordWrap; lineHeight: 1.35
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("Bundle server URL")
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
                color: Theme.ink
            }
            TextField {
                id: bundleUrlField
                objectName: "bundleUrlField"
                readonly property string validationMessage: oxygen.preferences.bundleUrlError(text)
                readonly property bool invalid: text.length > 0 && validationMessage.length > 0
                Layout.fillWidth: true; implicitHeight: Theme.controlHeight
                text: oxygen.preferences.bundleUrl
                placeholderText: qsTr("http://192.168.1.109:80/oxygen-bundles/")
                enabled: !oxygen.settingsLocked
                color: Theme.ink; placeholderTextColor: Theme.secondary
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
                leftPadding: 14; rightPadding: 14; selectByMouse: true
                background: Rectangle {
                    color: Theme.control; radius: Theme.radius
                    border.color: bundleUrlField.invalid ? Theme.error : Theme.ink
                    border.width: bundleUrlField.activeFocus || bundleUrlField.invalid ? 2 : 0
                }
                onEditingFinished: {
                    if (text.length === 0 || !validationMessage.length) {
                        if (oxygen.setBundleUrl(text)) text = oxygen.preferences.bundleUrl;
                    }
                }
                Accessible.name: qsTr("Bundle server URL")
            }
            Text {
                Layout.fillWidth: true
                text: bundleUrlField.invalid ? bundleUrlField.validationMessage
                    : qsTr("Oxygen downloads unlock files from this server. Use HTTPS or the local Oxygen feed.")
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
                color: bundleUrlField.invalid ? Theme.error : Theme.secondary
                wrapMode: Text.WordWrap; lineHeight: 1.35
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8
            CheckRow {
                Layout.fillWidth: true
                text: qsTr("Skip filler preparation")
                detail: qsTr("For networks that block automatic updates, or advanced workflows. Downloaded updates are still removed.")
                checked: oxygen.preferences.skipFiller
                enabled: !oxygen.settingsLocked
                onToggled: oxygen.setSkipFiller(checked)
            }
            Text {
                text: oxygen.selection.fillerDetail
                Layout.fillWidth: true; Layout.leftMargin: 30
                font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
                color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.35
            }
        }
    }
}
