import QtQuick
import QtQuick.Controls

Button {
    id: control
    property bool primary: false
    property bool quiet: false
    property bool destructive: false
    property bool keyboardActivation: false
    property bool keyboardFocusCue: false
    readonly property bool filled: primary || destructive
    function focusFromDialog(keyboard) {
        forceActiveFocus(keyboard ? Qt.TabFocusReason : Qt.OtherFocusReason);
        keyboardFocusCue = keyboard;
    }
    function clickFromKey(event) {
        if (event.isAutoRepeat) return;
        keyboardActivation = true;
        click();
        keyboardActivation = false;
    }
    implicitHeight: Math.max(Theme.controlHeight, textItem.implicitHeight + topPadding + bottomPadding)
    implicitWidth: Math.max(quiet ? Theme.controlHeight : 72,
                           textItem.implicitWidth + leftPadding + rightPadding)
    verticalPadding: 7
    horizontalPadding: quiet ? 10 : 16
    font.family: Theme.body
    font.pixelSize: Theme.labelSize
    font.weight: Font.Medium
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Keys.onReturnPressed: event => clickFromKey(event)
    Keys.onEnterPressed: event => clickFromKey(event)
    Keys.onSpacePressed: event => {
        keyboardActivation = true;
        event.accepted = false;
    }
    onReleased: Qt.callLater(() => keyboardActivation = false)
    onCanceled: keyboardActivation = false
    onPressed: keyboardFocusCue = false
    onActiveFocusChanged: if (!activeFocus) keyboardFocusCue = false
    background: ControlBackground {
        targetControl: control
        focusVisible: control.visualFocus || (control.activeFocus && control.keyboardFocusCue)
        readonly property color fill: control.destructive ? Theme.error : Theme.accent
        baseColor: control.quiet && !control.filled ? "transparent" : !control.enabled ? Theme.disabled
            : control.filled ? fill : Theme.paper
        hoverColor: control.filled ? Qt.darker(fill, 1.08) : Theme.control
        pressedColor: control.filled ? Qt.darker(fill, 1.16) : Theme.pressed
        border.width: !control.quiet && (!control.enabled || !control.filled) ? 1 : 0
    }
    contentItem: Text {
        id: textItem
        text: control.text
        textFormat: Text.PlainText
        font: control.font
        color: !control.enabled ? Theme.secondary : control.filled ? Theme.paper : control.quiet ? Theme.accent : Theme.ink
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    Accessible.name: control.text
}
