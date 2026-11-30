import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: panel
    property int destination: oxygen.previousSurface === App.Surface.Settings ? App.Surface.Home : oxygen.previousSurface
    function configureDevice(model, firmware) {
        oxygen.operation.reset();
        oxygen.setDevice(model, firmware);
    }
    title: qsTranslate("Main", "Developer controls")
    maxContentWidth: 620
    description: qsTr("Set mock device details and jump to any screen. Device writes stay off.")

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 12
        GridLayout {
            Layout.fillWidth: true
            Layout.maximumWidth: 550
            columns: width >= 440 ? 2 : 1
            columnSpacing: 18; rowSpacing: 16
            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 2
                Layout.alignment: Qt.AlignTop
                spacing: 6
                FieldLabel { text: qsTr("Model") }
                FormPicker {
                    Layout.fillWidth: true
                    model: oxygen.selection.devices; textRole: "label"; valueRole: "id"
                    currentValue: oxygen.selection.modelId
                    onActivated: panel.configureDevice(currentValue, oxygen.selection.firmware)
                    Accessible.name: qsTr("Mock model")
                }
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: 6
                FieldLabel { text: qsTr("Firmware") }
                TextField {
                    id: firmware
                    readonly property bool invalid: text.length > 0 && !oxygen.selection.firmwareValid
                    Layout.fillWidth: true; implicitHeight: Theme.controlHeight
                    text: oxygen.selection.firmware
                    font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
                    color: Theme.ink; leftPadding: 14; rightPadding: 14; selectByMouse: true
                    background: Rectangle {
                        color: Theme.paper; radius: Theme.radius
                        border.color: firmware.invalid ? Theme.error : firmware.activeFocus ? Theme.accent : Theme.controlBorder
                        border.width: firmware.activeFocus || firmware.invalid ? 2 : 1
                    }
                    onTextEdited: panel.configureDevice(oxygen.selection.modelId, text)
                    Accessible.name: qsTr("Mock firmware")
                }
                Text {
                    visible: firmware.invalid
                    Layout.fillWidth: true
                    text: qsTr("Enter a firmware version, such as 5.18.6.")
                    font.family: Theme.body; font.pixelSize: Theme.captionSize
                    color: Theme.error; wrapMode: Text.WordWrap
                }
            }
        }
        CheckRow {
            Layout.fillWidth: true
            text: qsTr("Device connected")
            checked: oxygen.devices.current.present
            onToggled: oxygen.setMockConnected(checked)
        }
    }
    GridLayout {
        Layout.fillWidth: true
        Layout.maximumWidth: panel.destination === App.Surface.Wizard ? 550 : 282
        columns: width >= 500 && panel.destination === App.Surface.Wizard ? 2 : 1
        columnSpacing: 18; rowSpacing: 16
        ColumnLayout {
            Layout.fillWidth: true; Layout.preferredWidth: 1
            spacing: 6
            FieldLabel { text: qsTr("Screen") }
            FormPicker {
                Layout.fillWidth: true
                model: [
                    {id: App.Surface.Home, name: qsTranslate("Sidebar", "Apps")},
                    {id: App.Surface.Devices, name: qsTranslate("Sidebar", "Devices")},
                    {id: App.Surface.Device, name: qsTranslate("DevicePage", "About device")},
                    {id: App.Surface.Details, name: qsTr("Device details")},
                    {id: App.Surface.Filler, name: qsTr("Filler files")},
                    {id: App.Surface.Wizard, name: qsTr("Unlock wizard")},
                    {id: App.Surface.Settings, name: qsTr("Settings")},
                    {id: App.Surface.Credits, name: qsTr("About Oxygen")},
                    {id: App.Surface.Logs, name: qsTr("Logs")}
                ]
                textRole: "name"; valueRole: "id"
                currentValue: panel.destination
                onActivated: panel.destination = currentValue
                Accessible.name: qsTr("Preview screen")
            }
        }
        ColumnLayout {
            visible: panel.destination === App.Surface.Wizard
            Layout.fillWidth: true; Layout.preferredWidth: 1
            spacing: 6
            FieldLabel { text: qsTr("Unlock method") }
            FormPicker {
                Layout.fillWidth: true
                model: oxygen.previewMethods; textRole: "name"; valueRole: "id"
                currentValue: oxygen.selection.selectedMethod
                onActivated: oxygen.setPreviewMethod(currentValue)
                Accessible.name: qsTr("Preview unlock method")
            }
        }
    }
    GridLayout {
        visible: panel.destination === App.Surface.Wizard
        Layout.fillWidth: true
        Layout.maximumWidth: 550
        columns: width >= 500 && oxygen.operation.status.taskChoices.length > 0 ? 2 : 1
        columnSpacing: 18; rowSpacing: 16
        ColumnLayout {
            Layout.fillWidth: true; Layout.preferredWidth: 1
            spacing: 6
            FieldLabel { text: qsTr("Stage") }
            FormPicker {
                Layout.fillWidth: true
                model: oxygen.operation.status.stages
                currentIndex: oxygen.operation.status.stage
                onActivated: oxygen.operation.preview(currentIndex)
                Accessible.name: qsTr("Preview stage")
            }
        }
        ColumnLayout {
            visible: oxygen.operation.status.taskChoices.length > 0
            Layout.fillWidth: true; Layout.preferredWidth: 1
            spacing: 6
            FieldLabel { text: qsTr("Step") }
            FormPicker {
                Layout.fillWidth: true
                model: oxygen.operation.status.taskChoices
                currentIndex: oxygen.operation.status.substep
                onActivated: oxygen.operation.preview(oxygen.operation.status.stage, currentIndex)
                Accessible.name: qsTr("Preview step")
            }
        }
    }
    ActionButton {
        text: qsTr("Open screen"); primary: true
        onClicked: {
            if (panel.destination === App.Surface.Details) oxygen.operation.preview();
            oxygen.surface = panel.destination;
        }
    }
    component FieldLabel: Text {
        font.family: Theme.body; font.weight: Font.Medium; font.pixelSize: Theme.labelSize
        color: Theme.ink
    }
}
