import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    title: qsTr("Logs")
    description: qsTr("Recent activity and errors. Copy these details when sharing a problem.")
    onVisibleChanged: if (!visible) copiedTimer.stop()
    Timer { id: copiedTimer; interval: 2000 }
    headerAction: Component {
        ActionButton {
            objectName: "copyLogsButton"
            text: copiedTimer.running ? qsTr("Copied") : qsTr("Copy logs")
            primary: true; enabled: logContent.length > 0
            onClicked: {
                logContent.selectAll();
                logContent.copy();
                logContent.deselect();
                copiedTimer.restart();
            }
        }
    }
    TextArea {
        Layout.fillWidth: true
        id: logContent
        text: root.visible ? oxygen.logs.text : ""; placeholderText: qsTr("No logs yet.")
        readOnly: true; selectByMouse: true; textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap
        font.family: Theme.monospace; font.pixelSize: 13; color: Theme.ink; placeholderTextColor: Theme.secondary
        padding: 0; background: null
        Accessible.name: qsTr("Session logs")
    }
}
