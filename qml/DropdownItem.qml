import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

MenuItem {
    id: entry
    property string keyHint: ""
    property bool choice: checkable
    property bool marked: checked
    implicitHeight: Math.max(32, implicitContentHeight + topPadding + bottomPadding)
    horizontalPadding: 10; verticalPadding: 7
    hoverEnabled: true
    font.family: Theme.body; font.pixelSize: Theme.labelSize; font.weight: Font.Normal
    Accessible.description: keyHint
    indicator: null
    arrow: null
    contentItem: RowLayout {
        spacing: 20
        opacity: entry.enabled ? 1 : 0.48
        Text {
            Layout.fillWidth: true; Layout.minimumWidth: 0
            text: entry.text; textFormat: Text.PlainText; font: entry.font
            color: Theme.ink; wrapMode: Text.Wrap
        }
        Text {
            visible: entry.choice || !!entry.keyHint
            Layout.minimumWidth: entry.choice ? 14 : implicitWidth
            text: entry.choice ? (entry.marked ? "✓" : "") : entry.keyHint
            textFormat: Text.PlainText; horizontalAlignment: Text.AlignRight
            font.family: Theme.body; font.pixelSize: entry.choice ? Theme.labelSize : Theme.captionSize
            color: entry.choice ? Theme.accent : Theme.secondary
            Accessible.ignored: true
        }
    }
    background: Rectangle {
        radius: 5
        color: !entry.enabled ? "transparent" : entry.down ? Theme.navSelection
            : entry.highlighted || entry.hovered || entry.visualFocus ? Theme.tint : "transparent"
    }
}
