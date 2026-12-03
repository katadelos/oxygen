pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

App.SurfacePage {
    id: page
    title: qsTranslate("Sidebar", "Shell")
    showBack: false
    maxContentWidth: width
    readonly property App.ShellSession session: oxygen.jobs.shell
    readonly property bool active: session.state === App.ShellSession.Active
    readonly property bool opening: session.state === App.ShellSession.Opening
    readonly property bool preview: oxygen.developerMode || oxygen.simulated
    readonly property bool unsupported: !preview && oxygen.deviceConnected && !oxygen.settingsLocked && oxygen.setupUnavailableForModel
    readonly property bool needsSetup: {
        if (preview || unsupported || session.available) return false;
        const reader = oxygen.devices.current;
        return !oxygen.jobs.pairedDevices.some(record => record.setupComplete && (!reader.present ||
            record.id === reader.id || (!!reader.session && record.session === reader.session)));
    }

    function openIfReady() {
        if (session.available && session.state === App.ShellSession.Idle)
            session.open();
    }
    Component.onCompleted: openIfReady()
    Connections {
        target: page.session
        function onPeerChanged() { page.openIfReady(); }
    }

    Item {
        Layout.fillWidth: true
        Layout.topMargin: Math.min(100, page.height * 0.16)
        implicitHeight: emptyContent.implicitHeight
        ColumnLayout {
            id: emptyContent
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, 440)
            spacing: 10
            App.AppIcon {
                Layout.alignment: Qt.AlignHCenter; Layout.bottomMargin: 4
                Layout.preferredWidth: 48; Layout.preferredHeight: 48
                appId: "kterm"; stroke: Theme.secondary
            }
            Text {
                Layout.fillWidth: true
                text: page.needsSetup ? qsTr("Set up your Kindle")
                    : !page.preview && !page.unsupported && oxygen.deviceConnected ? qsTr("Waiting for SSH")
                    : qsTr("Connect a paired Kindle")
                color: Theme.ink; font.family: Theme.display; font.weight: Font.DemiBold
                font.pixelSize: Theme.sectionSize; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            Text {
                Layout.fillWidth: true
                text: page.preview ? qsTr("The shell is available with a real Kindle connected over SSH.")
                    : page.unsupported ? qsTranslate("AppView", "Setup is unavailable for this Kindle model.")
                    : page.needsSetup ? qsTr("Connect your Kindle over USB, then choose Device setup in Apps.")
                    : qsTr("Open Oxygen in your Kindle library, then connect the USB cable to start a shell.")
                color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.bodySize
                horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            }
            App.ActionButton {
                Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 8
                primary: page.needsSetup
                text: page.needsSetup ? qsTranslate("DevicesPage", "Open Apps") : qsTr("View devices")
                onClicked: oxygen.surface = page.needsSetup ? App.Surface.Home : App.Surface.Devices
            }
        }
    }

    viewport: session.state === App.ShellSession.Idle ? null : workspace
    Component {
        id: workspace
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            Rectangle {
                Layout.fillWidth: true; implicitHeight: bar.implicitHeight + 12
                color: Theme.paper
                RowLayout {
                    id: bar
                    anchors.fill: parent
                    anchors.leftMargin: 16; anchors.rightMargin: 12; anchors.topMargin: 6; anchors.bottomMargin: 6
                    spacing: 10
                    Rectangle {
                        implicitWidth: 7; implicitHeight: 7; radius: 4
                        color: page.active ? Theme.success : page.opening ? Theme.accent : Theme.secondary
                        Accessible.ignored: true
                    }
                    Text {
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        text: page.session.message || (page.opening ? qsTr("Opening shell…")
                            : [oxygen.connectedDeviceName, qsTranslate("AppView", "SSH over USB")].filter(Boolean).join(" · "))
                        color: Theme.ink; font.family: Theme.body; font.pixelSize: Theme.labelSize
                        textFormat: Text.PlainText; wrapMode: Text.Wrap
                        Accessible.role: Accessible.StaticText
                    }
                    App.ActionButton {
                        id: edit
                        text: qsTr("Edit") + "  ▾"; quiet: true
                        implicitHeight: 32; horizontalPadding: 8
                        enabled: page.active || terminal.hasSelection
                        Accessible.name: qsTr("Edit")
                        onClicked: editMenu.popup(edit, 0, height)
                        Keys.onDownPressed: click()
                    }
                    App.ActionButton {
                        implicitHeight: 32; horizontalPadding: 12
                        primary: page.session.available && !page.active && !page.opening
                        text: !page.session.available ? qsTr("View devices") : page.opening ? qsTranslate("DevicePage", "Cancel")
                            : page.active ? qsTr("Close shell") : qsTr("New shell")
                        onClicked: {
                            if (!page.session.available) oxygen.surface = App.Surface.Devices;
                            else if (page.active || page.opening) page.session.close();
                            else page.session.open();
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                color: "#1f252e"
                App.TerminalView {
                    id: terminal
                    objectName: "terminal"
                    anchors.fill: parent
                    session: page.session
                    font.family: Theme.monospace; font.pixelSize: 14
                    Accessible.role: Accessible.Terminal
                    Accessible.name: qsTr("Kindle terminal")
                    Accessible.description: visibleText
                    Component.onCompleted: if (page.active) forceActiveFocus()
                    Connections {
                        target: page
                        function onActiveChanged() { if (page.active) terminal.forceActiveFocus(); }
                    }
                }

                Menu {
                    id: editMenu
                    popupType: Popup.Item
                    margins: 8
                    width: Math.min(Math.max(copyItem.implicitWidth, pasteItem.implicitWidth, clearItem.implicitWidth)
                        + leftPadding + rightPadding, (Overlay.overlay?.width || page.width) - 2 * margins)
                    property bool returnToTerminal: false
                    function restoreFocus() {
                        if (!returnToTerminal) return;
                        returnToTerminal = false;
                        Qt.callLater(terminal.forceActiveFocus, Qt.OtherFocusReason);
                    }
                    function run(command) {
                        command();
                        returnToTerminal = true;
                        if (visible) close();
                        else restoreFocus();
                    }
                    onClosed: restoreFocus()
                    EditCommand {
                        id: copyItem
                        text: qsTr("Copy selection"); keyHint: Qt.platform.os === "osx" ? "⌘C" : "Ctrl+Shift+C"
                        enabled: terminal.hasSelection
                        onTriggered: editMenu.run(terminal.copySelection)
                    }
                    EditCommand {
                        id: pasteItem
                        text: qsTr("Paste"); keyHint: Qt.platform.os === "osx" ? "⌘V" : "Ctrl+Shift+V"
                        enabled: page.active
                        onTriggered: editMenu.run(terminal.pasteClipboard)
                    }
                    EditCommand {
                        id: clearItem
                        text: qsTr("Clear screen"); keyHint: Qt.platform.os === "osx" ? "⌃L" : "Ctrl+L"
                        enabled: page.active
                        onTriggered: editMenu.run(terminal.clearScreen)
                    }
                }
            }
        }
    }

    component EditCommand: MenuItem {
        id: command
        required property string keyHint
        Accessible.description: keyHint
        contentItem: RowLayout {
            spacing: 20
            Text {
                Layout.fillWidth: true
                text: command.text; font: command.font; elide: Text.ElideRight
                color: command.highlighted ? command.palette.highlightedText : command.palette.text
            }
            Text {
                text: command.keyHint; font.family: Theme.body; font.pixelSize: Theme.captionSize
                color: command.highlighted ? command.palette.highlightedText : Theme.secondary
            }
        }
    }
}
