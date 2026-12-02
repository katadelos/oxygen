import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

Rectangle {
    id: sidebar
    readonly property int mastheadHeight: 72
    color: Theme.sidebar

    Rectangle {
        anchors.right: parent.right
        width: 1; height: parent.height; color: Theme.border
    }
    Item {
        id: masthead
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        height: sidebar.mastheadHeight
        RowLayout {
            anchors.left: parent.left; anchors.leftMargin: 22; anchors.verticalCenter: parent.verticalCenter
            spacing: 9
            Image {
                Layout.preferredWidth: 35; Layout.preferredHeight: 35
                source: "qrc:/packaging/linux/oxygen.svg"
                fillMode: Image.PreserveAspectFit; mipmap: true
            }
            Text {
                text: "Oxygen"; color: Theme.ink
                font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: 23; font.letterSpacing: -0.4
            }
        }
    }
    ColumnLayout {
        visible: oxygen.preferences.languageChosen
        anchors.top: masthead.bottom; anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.topMargin: 14; anchors.bottomMargin: 14; anchors.leftMargin: 12; anchors.rightMargin: 12
        spacing: 4
        NavItem {
            id: apps
            text: qsTr("Apps")
            highlighted: oxygen.sidebarSection === App.Surface.Home
            onClicked: oxygen.surface = App.Surface.Home
            leading: Component {
                Grid {
                    columns: 2; spacing: 3
                    Repeater {
                        model: 4
                        Rectangle {
                            width: 6; height: 6; radius: 1.4
                            color: "transparent"
                            border.color: apps.iconColor
                        }
                    }
                }
            }
        }
        NavItem {
            id: devices
            text: qsTr("Devices")
            highlighted: oxygen.sidebarSection === App.Surface.Devices
            onClicked: oxygen.surface = App.Surface.Devices
            leading: Component {
                Rectangle {
                    width: 13; height: 17; radius: 2.5
                    color: "transparent"; border.color: devices.iconColor
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 3
                        width: 5; height: 1.5; radius: 0.75; color: devices.iconColor
                    }
                }
            }
        }
        NavItem {
            id: shell
            objectName: "shellNav"
            text: qsTr("Shell")
            highlighted: oxygen.sidebarSection === App.Surface.Shell
            onClicked: oxygen.surface = App.Surface.Shell
            leading: Component { AppIcon { appId: "kterm"; stroke: shell.iconColor; scale: 0.85 } }
        }
        Item { Layout.fillHeight: true }
        Rectangle {
            Layout.fillWidth: true; Layout.leftMargin: 10; Layout.rightMargin: 10; Layout.bottomMargin: 6
            implicitHeight: 1; color: Theme.border
        }
        NavItem {
            id: settings
            text: qsTranslate("SettingsPage", "Settings")
            highlighted: oxygen.sidebarSection === App.Surface.Settings
            onClicked: oxygen.surface = App.Surface.Settings
            leading: Component {
                Column {
                    spacing: 3
                    Repeater {
                        model: [4, 10]
                        Item {
                            id: track
                            required property int modelData
                            width: 16; height: 5
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width; height: 1.5; radius: 0.75; color: settings.iconColor
                            }
                            Rectangle {
                                x: track.modelData; width: 4; height: parent.height; radius: 1.5
                                color: settings.iconColor
                            }
                        }
                    }
                }
            }
        }
    }
    component NavItem: ItemDelegate {
        id: row
        required property Component leading
        readonly property color iconColor: highlighted ? Theme.accent : Theme.secondary
        Layout.fillWidth: true
        implicitHeight: Math.max(40, label.implicitHeight + 12)
        leftPadding: 15; rightPadding: 12
        hoverEnabled: true; focusPolicy: Qt.StrongFocus
        Accessible.name: text
        Accessible.selected: highlighted
        contentItem: RowLayout {
            spacing: 12
            Item {
                Layout.preferredWidth: 19; Layout.preferredHeight: 19
                Loader { anchors.centerIn: parent; sourceComponent: row.leading }
            }
            Text {
                id: label
                Layout.fillWidth: true
                text: row.text; textFormat: Text.PlainText
                font.family: Theme.body; font.weight: row.highlighted ? Font.DemiBold : Font.Medium
                font.pixelSize: Theme.labelSize; color: row.highlighted ? Theme.accent : Theme.secondary
                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            }
        }
        background: ControlBackground {
            targetControl: row; radius: 6
            baseColor: row.highlighted ? Theme.navSelection : "transparent"
            hoverColor: row.highlighted ? Theme.navSelection : Theme.pressed
        }
    }
}
