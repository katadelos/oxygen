pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

App.SurfacePage {
    id: page
    title: qsTranslate("Sidebar", "Shell")
    showBack: false
    maxContentWidth: Theme.workspaceWidth
    readonly property App.ShellSession session: oxygen.jobs.shell
    readonly property bool live: session.state === App.ShellSession.Active || session.state === App.ShellSession.Opening

    function openIfReady() {
        if (session.available && session.state === App.ShellSession.Idle)
            session.open();
    }
    Component.onCompleted: openIfReady()
    Connections {
        target: page.session
        function onPeerChanged() { page.openIfReady(); }
    }

    headerAction: session.available ? shellAction : null
    Component {
        id: shellAction
        App.ActionButton {
            text: page.live ? qsTr("Close shell") : qsTr("New shell")
            onClicked: page.live ? page.session.close() : page.session.open()
        }
    }

    Pane {
        Layout.fillWidth: true
        implicitHeight: Math.max(110, implicitContentHeight + topPadding + bottomPadding)
        horizontalPadding: Theme.panelInset; verticalPadding: 16
        background: Rectangle { color: Theme.paper; radius: Theme.panelRadius; border.color: Theme.border }
        contentItem: RowLayout {
            spacing: 18
            App.KindleIcon {}
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.textGap
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Connect a paired Kindle")
                    color: Theme.ink; font.family: Theme.display; font.weight: Font.DemiBold
                    font.pixelSize: Theme.sectionSize; wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                }
                Text {
                    Layout.fillWidth: true
                    text: oxygen.developerMode || oxygen.simulated
                        ? qsTr("The shell is available with a real Kindle connected over SSH.")
                        : qsTr("Open Oxygen in your Kindle library, then connect the USB cable to start a shell.")
                    color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    viewport: session.state === App.ShellSession.Idle ? null : terminalPane
    Component {
        id: terminalPane
        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: page.contentGutter; anchors.rightMargin: page.contentGutter
            anchors.topMargin: Theme.pageTop; anchors.bottomMargin: Theme.pageTop
            spacing: 10
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true
                radius: Theme.panelRadius; color: "#1f252e"
                App.TerminalView {
                    id: terminal
                    objectName: "terminal"
                    anchors.fill: parent
                    session: page.session
                    font.family: Theme.monospace; font.pixelSize: 14
                    Accessible.role: Accessible.Terminal
                    Accessible.name: qsTr("Kindle terminal")
                    Accessible.description: terminal.visibleText
                    Component.onCompleted: if (page.session.state === App.ShellSession.Active) forceActiveFocus()
                    Connections {
                        target: page.session
                        function onStateChanged() {
                            if (page.session.state === App.ShellSession.Active && !page.session.message)
                                terminal.forceActiveFocus();
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                text: page.session.state === App.ShellSession.Opening ? qsTr("Opening shell…") : page.session.message
                visible: !!text
                Accessible.role: Accessible.StaticText
                color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
                wrapMode: Text.Wrap
            }
        }
    }
}
