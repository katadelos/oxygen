import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    required property var catalogs
    readonly property bool failed: catalogs.error.length > 0
    width: 440; height: 220
    minimumWidth: 340; minimumHeight: content.implicitHeight + 48
    title: "Oxygen"
    color: Theme.canvas
    Timer {
        interval: 400; running: true
        onTriggered: window.show()
    }
    ColumnLayout {
        id: content
        anchors.centerIn: parent
        width: parent.width - 48
        spacing: 12
        ActivityIndicator {
            visible: !window.failed
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            Layout.fillWidth: true
            text: window.failed ? window.catalogs.error : qsTr("Loading catalogs…")
            textFormat: Text.PlainText; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
            font.family: Theme.body; font.pixelSize: Theme.bodySize; color: Theme.ink
        }
        ActionButton {
            visible: window.failed
            Layout.alignment: Qt.AlignHCenter
            primary: true; text: qsTr("Try again")
            onClicked: window.catalogs.refresh()
        }
    }
}
