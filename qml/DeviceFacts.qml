import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Pane {
    id: root
    required property var facts
    padding: 0
    background: Rectangle {
        color: Theme.paper; radius: Theme.panelRadius
        border.color: Theme.border
    }
    contentItem: ColumnLayout {
        spacing: 0
        Repeater {
            model: root.facts
            delegate: Item {
                id: fact
                required property var modelData
                required property int index
                readonly property string value: modelData.value || qsTranslate("DevicePage", "Not reported")
                Layout.fillWidth: true
                implicitHeight: Math.max(Theme.rowHeight, fields.implicitHeight + 28)
                Accessible.role: Accessible.StaticText
                Accessible.name: [modelData.label, value, modelData.detail].filter(Boolean).join(", ")
                Rectangle {
                    visible: fact.index > 0
                    anchors.left: parent.left; anchors.right: parent.right
                    anchors.leftMargin: Theme.panelInset; anchors.rightMargin: Theme.panelInset
                    height: 1; color: Theme.divider
                }
                GridLayout {
                    id: fields
                    readonly property bool stacked: root.width < 400
                    readonly property bool wrapDetail: root.width < 560
                    columns: stacked ? 1 : wrapDetail ? 2 : 3
                    anchors.left: parent.left; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: Theme.panelInset; anchors.rightMargin: Theme.panelInset
                    columnSpacing: Theme.panelInset; rowSpacing: Theme.textGap
                    Text {
                        Layout.row: 0; Layout.column: 0
                        Layout.preferredWidth: fields.stacked ? -1 : Math.min(150, root.availableWidth * 0.32)
                        Layout.fillWidth: fields.stacked
                        text: fact.modelData.label; textFormat: Text.PlainText
                        font.family: Theme.body; font.pixelSize: Theme.labelSize
                        color: Theme.secondary; wrapMode: Text.Wrap
                        Accessible.ignored: true
                    }
                    Text {
                        Layout.row: fields.stacked ? 1 : 0; Layout.column: fields.stacked ? 0 : 1
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: fact.value; textFormat: Text.PlainText
                        font.family: fact.modelData.identifier ? Theme.monospace : Theme.body
                        font.pixelSize: Theme.keySize; font.weight: Font.DemiBold
                        color: Theme.ink; wrapMode: Text.Wrap
                        Accessible.ignored: true
                    }
                    Text {
                        visible: !!fact.modelData.detail
                        Layout.row: fields.stacked ? 2 : fields.wrapDetail ? 1 : 0
                        Layout.column: fields.stacked ? 0 : fields.wrapDetail ? 1 : 2
                        Layout.maximumWidth: fields.wrapDetail ? Infinity : root.availableWidth * 0.4
                        Layout.alignment: fields.wrapDetail ? Qt.AlignLeft : Qt.AlignRight
                        text: fact.modelData.detail || ""; textFormat: Text.PlainText
                        font.family: Theme.body; font.pixelSize: Theme.labelSize
                        color: Theme.secondary; wrapMode: Text.Wrap
                        Accessible.ignored: true
                    }
                }
            }
        }
    }
}
