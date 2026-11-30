import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    title: qsTr("Logs")
    description: qsTr("Recent activity and errors. Copy these details when sharing a problem.")
    maxContentWidth: width

    readonly property string entries: visible ? oxygen.logs.text : ""

    function formatEntries(value) {
        if (!value.length) return "";
        const escaped = value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
        return escaped.split("\n").map(entry => {
            const line = entry.replace(/^(\S+) (\[[A-Z]+\])/, (prefix, time, level) => {
                const severity = level === "[ERROR]" || level === "[FATAL]" ? Theme.error : Theme.secondary;
                return '<span style="color:' + Theme.secondary + '">' + time + '</span> '
                    + '<span style="color:' + severity + '; font-weight:600">' + level + '</span>';
            });
            return '<p style="margin:0; margin-bottom:6px; margin-left:20px; text-indent:-20px; white-space:pre-wrap">'
                + line + '</p>';
        }).join("");
    }

    Timer { id: copiedTimer; interval: 2000 }
    headerAction: Component {
        ActionButton {
            objectName: "copyLogsButton"
            text: copiedTimer.running ? qsTr("Copied") : qsTr("Copy logs")
            enabled: root.entries.length > 0
            onClicked: {
                oxygen.logs.copyToClipboard();
                copiedTimer.restart();
            }
        }
    }

    TextArea {
        Layout.fillWidth: true
        text: root.formatEntries(root.entries)
        placeholderText: qsTr("No logs yet.")
        readOnly: true
        selectByMouse: true
        textFormat: TextEdit.RichText
        wrapMode: TextEdit.Wrap
        padding: 16
        font.family: Theme.monospace
        font.pixelSize: Theme.captionSize
        color: Theme.ink
        placeholderTextColor: Theme.secondary
        background: Rectangle {
            radius: Theme.radius
            color: Theme.paper
            border.color: Theme.border
        }
        Accessible.name: qsTr("Session logs")
    }
}
