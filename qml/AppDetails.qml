import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    required property var app
    required property string devicePlatform
    required property bool kindleConnected
    required property bool selected
    required property bool busy
    required property bool canUninstall
    readonly property string parentNames: app?.installed ? app.requiredBy?.join(", ") || "" : ""
    signal selectApp()
    signal uninstall(ActionButton invoker)
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(540, parent.width - 48)
    height: Math.min(parent.height - 64, body.implicitHeight + topPadding + bottomPadding)
    padding: 24; modal: true; focus: true; popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    header: null; footer: null
    title: app?.name || ""
    Overlay.modal: Rectangle { color: Qt.alpha(Theme.ink, 0.28) }
    background: Rectangle { radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border }
    contentItem: ScrollView {
        id: scroller
        contentWidth: availableWidth; clip: true
        ColumnLayout {
            id: body
            width: scroller.availableWidth; spacing: 16
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                AppTile { app: dialog.app; size: 44 }
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: dialog.app?.name || ""; textFormat: Text.PlainText; wrapMode: Text.Wrap
                    font.family: Theme.display; font.pixelSize: Theme.titleSize; font.weight: Font.DemiBold
                    color: Theme.ink; Accessible.role: Accessible.Heading
                }
            }
            Text {
                visible: text.length > 0; Layout.fillWidth: true
                text: dialog.app?.description || ""; textFormat: Text.PlainText
                color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.bodySize
                lineHeight: 1.17; wrapMode: Text.Wrap
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
            GridLayout {
                Layout.fillWidth: true
                columns: 2; columnSpacing: 20; rowSpacing: 7
                FactLabel { text: qsTr("Package") }
                Fact { text: dialog.app?.id || ""; font.family: Theme.monospace }
                FactLabel { text: qsTr("Category") }
                Fact { text: dialog.app?.category || "" }
                FactLabel { visible: !!dialog.app?.version; text: qsTr("Version") }
                Fact { visible: !!dialog.app?.version; text: dialog.app?.version || "" }
                FactLabel { text: qsTr("Kindle platforms") }
                Fact { text: dialog.app?.platforms?.join(", ") || qsTr("Unknown") }
                FactLabel { visible: !!dialog.parentNames; text: qsTr("Required by") }
                Fact { visible: !!dialog.parentNames; text: dialog.parentNames }
            }
            Text {
                Layout.fillWidth: true
                text: {
                    if (!dialog.kindleConnected) return qsTr("Connect a Kindle to check compatibility.");
                    if (dialog.app?.installed)
                        return dialog.app.isCore ? qsTr("Required by the Kindle system") : qsTr("Installed on your Kindle.");
                    if (dialog.app?.reason) return dialog.app.reason;
                    if (dialog.devicePlatform && dialog.app?.available)
                        return qsTr("Compatible with your Kindle (%1).").arg(dialog.devicePlatform);
                    return qsTr("Choose your model and firmware to check compatibility.");
                }
                textFormat: Text.PlainText; wrapMode: Text.Wrap
                font.family: Theme.body; font.pixelSize: Theme.labelSize; font.weight: Font.Medium
                color: dialog.kindleConnected && (dialog.app?.installed || (dialog.devicePlatform && dialog.app?.available))
                    ? Theme.success : Theme.secondary
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight; Layout.topMargin: 3
                spacing: 8
                ActionButton { text: qsTr("Close"); onClicked: dialog.close() }
                ActionButton {
                    visible: !dialog.app?.installed && (!!dialog.app?.available || dialog.selected)
                    enabled: !dialog.busy
                    text: dialog.selected ? qsTr("Deselect") : qsTr("Select for installation")
                    primary: true
                    onClicked: dialog.selectApp()
                }
                ActionButton {
                    id: uninstallButton
                    visible: !!dialog.app?.installed && dialog.app.removable
                    enabled: !dialog.busy && dialog.canUninstall
                    text: qsTr("Uninstall")
                    onClicked: dialog.uninstall(uninstallButton)
                }
            }
        }
    }
    component FactLabel: Text {
        Layout.alignment: Qt.AlignTop; textFormat: Text.PlainText
        color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.captionSize
    }
    component Fact: Text {
        Layout.fillWidth: true; Layout.minimumWidth: 0; wrapMode: Text.Wrap
        textFormat: Text.PlainText; color: Theme.ink; font.family: Theme.body; font.pixelSize: Theme.labelSize
    }
}
