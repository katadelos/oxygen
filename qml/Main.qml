import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    visible: true
    width: 1100; height: 820
    minimumWidth: 800; minimumHeight: 680
    title: "Oxygen"
    color: Theme.paper
    font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize; font.weight: Font.Normal
    palette { window: Theme.paper; windowText: Theme.ink; base: Theme.paper; text: Theme.ink; button: Theme.paper; buttonText: Theme.ink; highlight: Theme.ink; highlightedText: Theme.paper }
    readonly property bool connected: oxygen.devices.devices.length > 0 || !!oxygen.jobs.agent.connected

    header: Rectangle {
        height: 64; color: Theme.paper
        RowLayout {
            anchors.fill: parent; anchors.leftMargin: Theme.pageGutter; anchors.rightMargin: Theme.pageGutter
            spacing: 18
            Text { text: "Oxygen"; font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: 24; color: Theme.ink }
            Item { Layout.fillWidth: true }
            Rectangle {
                implicitWidth: connectionStatus.implicitWidth + 24
                implicitHeight: 36
                radius: 18
                color: window.connected ? "#edf7ef" : "#f5f5f2"
                RowLayout {
                    id: connectionStatus
                    anchors.centerIn: parent
                    spacing: 9
                    Rectangle {
                        implicitWidth: 8; implicitHeight: 8; radius: 4
                        color: window.connected ? "#28854a" : "#91918b"
                    }
                    Text {
                        text: oxygen.developerMode ? window.connected ? qsTr("Preview · connected") : qsTr("Preview · disconnected")
                            : oxygen.simulated ? qsTr("Preview")
                            : window.connected ? qsTr("Kindle connected") : qsTr("No Kindle connected")
                        font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.captionSize
                        color: window.connected ? "#236d3d" : Theme.secondary
                    }
                }
                HoverHandler { id: connectionHover }
                ToolTip.visible: connectionHover.hovered && window.connected && !!oxygen.connectionChannel
                ToolTip.text: oxygen.connectionChannel || ""
                ToolTip.delay: 300
            }
            ActionButton {
                id: menuButton
                objectName: "appMenuButton"
                text: "⋯"; quiet: true; implicitWidth: 40; font.pixelSize: 22
                Accessible.name: qsTr("Menu")
                onClicked: appMenu.open()
                Menu {
                    id: appMenu
                    y: menuButton.height + 6; x: menuButton.width - width
                    implicitWidth: 232; padding: 6
                    popupType: Popup.Item
                    background: Rectangle {
                        color: Theme.paper; radius: 10
                        border.width: 1; border.color: Theme.border
                        Rectangle {
                            z: -1; x: 0; y: 4; width: parent.width; height: parent.height
                            radius: parent.radius; color: "#12000000"
                        }
                    }
                    MenuEntry { text: qsTr("Apps"); onTriggered: oxygen.surface = App.Surface.Home }
                    MenuEntry { text: qsTr("Settings"); onTriggered: oxygen.surface = App.Surface.Settings }
                    MenuEntry { text: qsTr("Logs"); onTriggered: oxygen.surface = App.Surface.Logs }
                    MenuEntry { text: qsTr("About Oxygen"); onTriggered: oxygen.surface = App.Surface.Credits }
                    MenuEntry { text: qsTr("Language · %1").arg(oxygen.preferences.languageName); onTriggered: oxygen.preferences.showLanguageSelection() }
                    MenuSeparator {
                        padding: 6
                        contentItem: Rectangle { implicitWidth: 200; implicitHeight: 1; color: Theme.divider }
                    }
                    MenuEntry {
                        text: qsTr("Developer Mode"); checkable: true; checked: oxygen.developerMode
                        onTriggered: {
                            oxygen.setDeveloperMode(!oxygen.developerMode);
                            oxygen.surface = App.Surface.Home;
                            if (oxygen.developerMode) { oxygen.preferences.acceptLanguage(); oxygen.surface = App.Surface.Developer; }
                        }
                    }
                    MenuEntry {
                        text: qsTr("Developer controls"); visible: oxygen.developerMode
                        onTriggered: {
                            oxygen.surface = App.Surface.Developer;
                        }
                    }
                }
            }
        }
    }
    Loader {
        anchors.fill: parent
        source: oxygen.preferences.languageChosen ? oxygen.surfacePage : "LanguagePage.qml"
    }

    component MenuEntry: MenuItem {
        id: entry
        implicitHeight: visible ? 40 : 0
        leftPadding: 14; rightPadding: 14
        font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
        hoverEnabled: true
        contentItem: Text { text: entry.text; font: entry.font; color: Theme.ink; verticalAlignment: Text.AlignVCenter; rightPadding: entry.checkable ? 24 : 0 }
        indicator: Text { x: entry.width - width - 14; y: Math.round((entry.height - height) / 2); visible: entry.checkable && entry.checked; text: "✓"; font.family: Theme.body; font.pixelSize: 15; color: Theme.ink }
        background: Rectangle { radius: 6; color: entry.highlighted || entry.hovered ? "#f0f1ec" : "transparent" }
    }
}
