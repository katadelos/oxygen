import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root
    default property alias content: body.data
    property string title: ""
    property string description: ""
    property string backLabel: qsTr("Back")
    property bool showBack: true
    property real maxContentWidth: Theme.pageWidth
    property Component headerAction
    property string transitionKey: ""
    property bool componentReady: false
    function goBack() { oxygen.goBack(); }
    function reveal() {
        if (!componentReady || !visible) return;
        scroll.contentY = 0;
        forceActiveFocus(Qt.OtherFocusReason);
        entrance.restart();
    }
    onVisibleChanged: {
        if (visible && componentReady) Qt.callLater(reveal);
        else entrance.stop();
    }
    onTransitionKeyChanged: if (componentReady) Qt.callLater(reveal)
    Component.onCompleted: componentReady = true

    data: [
        Flickable {
            id: scroll
            anchors.fill: parent
            clip: true
            contentWidth: width
            contentHeight: page.implicitHeight + Theme.pageTop + 40
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            transform: Translate { id: slide }
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            ActionButton {
                visible: root.showBack
                x: page.x - width - 16
                y: page.y
                implicitWidth: Theme.controlHeight
                text: "\u2190"
                font.pixelSize: 24
                quiet: true
                Accessible.name: root.backLabel
                onClicked: root.goBack()
            }

            ColumnLayout {
                id: page
                readonly property real gutter: root.width < 560 ? 20 : Theme.pageGutter
                readonly property real backGutter: root.showBack ? Theme.controlHeight + 16 : 0
                width: Math.min(root.maxContentWidth, Math.max(0, scroll.width - 2 * gutter - backGutter))
                x: Math.max(gutter + backGutter, (scroll.width - width) / 2)
                y: Theme.pageTop
                spacing: 24

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 20
                    visible: root.title.length > 0 || root.description.length > 0 || headerLoader.active
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: root.title
                            color: Theme.ink
                            font.family: Theme.display; font.styleName: "Medium"
                            font.weight: Font.Normal; font.pixelSize: Theme.titleSize
                            wrapMode: Text.WordWrap
                            lineHeight: 1.2
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: root.description
                            color: Theme.secondary
                            font.family: Theme.body; font.styleName: "Regular"
                            font.pixelSize: Theme.bodySize
                            wrapMode: Text.WordWrap
                            lineHeight: 1.4
                        }
                    }
                    Loader {
                        id: headerLoader
                        active: root.headerAction !== null
                        visible: active
                        sourceComponent: root.headerAction
                        Layout.alignment: Qt.AlignTop
                        Layout.preferredWidth: item ? item.implicitWidth : 0
                        Layout.preferredHeight: item ? item.implicitHeight : 0
                    }
                }
                ColumnLayout {
                    id: body
                    Layout.fillWidth: true
                    spacing: 24
                }
            }
        },
        ParallelAnimation {
            id: entrance
            NumberAnimation { target: scroll; property: "opacity"; from: 0; to: 1; duration: 180; easing.type: Easing.OutCubic }
            NumberAnimation { target: slide; property: "y"; from: 10; to: 0; duration: 180; easing.type: Easing.OutCubic }
        }
    ]
}
