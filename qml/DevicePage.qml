import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    title: qsTr("About device")

    Text {
        Layout.fillWidth: true
        text: oxygen.deviceConnected ? oxygen.selection.deviceName : qsTr("Connect your Kindle to see its details.")
        font.family: Theme.display; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize
        color: Theme.ink; wrapMode: Text.WordWrap
    }
    ColumnLayout {
        visible: oxygen.deviceConnected
        Layout.fillWidth: true
        spacing: 0
        Repeater {
            model: [
                {label: qsTr("Model"), value: oxygen.selection.deviceName},
                {label: qsTr("Firmware"), value: oxygen.selection.firmware},
                {label: qsTr("Connection"), value: oxygen.connectionChannel},
                {label: "Gold", value: oxygen.jobs.agent.connected ? oxygen.jobs.agent.goldVersion : ""},
                {label: "Oxide", value: oxygen.jobs.agent.connected ? oxygen.jobs.agent.oxideVersion : ""}
            ]
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 18; Layout.bottomMargin: 18
                    spacing: 24
                    Text {
                        text: modelData.label
                        font.family: Theme.body; font.pixelSize: Theme.bodySize
                        color: Theme.secondary
                    }
                    Text {
                        Layout.fillWidth: true
                        text: modelData.value || qsTr("Not reported")
                        horizontalAlignment: Text.AlignRight
                        font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.bodySize
                        color: Theme.ink; wrapMode: Text.WordWrap
                    }
                }
                Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
            }
        }
    }
    Text {
        visible: oxygen.deviceConnected && !oxygen.jobs.agent.connected
        Layout.fillWidth: true
        text: qsTr("Open Oxygen on your Kindle to read its installed Gold and Oxide versions.")
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: Theme.secondary; wrapMode: Text.WordWrap
    }
}
