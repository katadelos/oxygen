import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    property string message
    property string confirmText
    property bool confirmEnabled: true
    property ActionButton invoker
    property bool showKeyboardFocus: false
    function openFrom(control) {
        invoker = control;
        showKeyboardFocus = control.keyboardActivation;
        open();
    }
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(440, parent.width - 48)
    padding: 24
    modal: true; focus: true
    popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape
    header: null; footer: null
    onOpened: cancelButton.focusFromDialog(showKeyboardFocus)
    onClosed: {
        if (invoker && invoker.visible && invoker.enabled)
            invoker.focusFromDialog(showKeyboardFocus);
        invoker = null;
    }

    Overlay.modal: Rectangle { color: Qt.alpha(Theme.ink, 0.28) }
    background: Item {
        Rectangle {
            y: 3; width: parent.width; height: parent.height
            radius: 10; color: Qt.alpha(Theme.ink, 0.1)
        }
        Rectangle {
            anchors.fill: parent
            radius: 10; color: Theme.paper; border.color: Theme.border
        }
    }
    contentItem: ColumnLayout {
        spacing: 0
        Text {
            Layout.fillWidth: true
            text: dialog.title; textFormat: Text.PlainText
            font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: Theme.sectionSize
            font.letterSpacing: -0.3
            color: Theme.ink; wrapMode: Text.WordWrap
            lineHeightMode: Text.FixedHeight; lineHeight: 25
            Accessible.role: Accessible.Heading
        }
        Text {
            Layout.fillWidth: true; Layout.topMargin: 9
            text: dialog.message; textFormat: Text.PlainText
            font.family: Theme.body; font.pixelSize: Theme.bodySize
            color: Theme.secondary; wrapMode: Text.WordWrap
            lineHeightMode: Text.FixedHeight; lineHeight: 22
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight; Layout.topMargin: 24
            spacing: 8
            ActionButton {
                id: cancelButton
                objectName: "dialogCancelButton"
                text: qsTranslate("DevicePage", "Cancel")
                KeyNavigation.tab: confirmButton.enabled ? confirmButton : cancelButton
                KeyNavigation.backtab: confirmButton.enabled ? confirmButton : cancelButton
                onClicked: dialog.reject()
            }
            ActionButton {
                id: confirmButton
                objectName: "dialogConfirmButton"
                text: dialog.confirmText
                destructive: true; enabled: dialog.confirmEnabled
                KeyNavigation.tab: cancelButton
                KeyNavigation.backtab: cancelButton
                onClicked: dialog.accept()
            }
        }
    }
}
