import QtQuick

Item {
    id: icon
    property bool classic: false
    property color ink: Theme.secondary
    implicitWidth: 46; implicitHeight: 65
    Accessible.ignored: true

    Item {
        width: 44; height: 62
        anchors.centerIn: parent
        scale: Math.min(icon.width / width, icon.height / height)
        Rectangle {
            anchors.fill: parent; anchors.margins: 1.5
            radius: 4.5; antialiasing: true
            color: Theme.paper; border.color: icon.ink; border.width: 1.5
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 4.5; anchors.rightMargin: 4.5
                anchors.topMargin: 4.5; anchors.bottomMargin: icon.classic ? 12 : 9
                color: Theme.control; border.color: Theme.border; radius: 1.5
            }
            Row {
                visible: icon.classic
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom; anchors.bottomMargin: 3.5
                spacing: 2.5
                Repeater {
                    model: 5
                    delegate: Rectangle {
                        required property int index
                        width: index === 2 ? 7 : 3; height: index === 2 ? 5 : 1.5
                        y: index === 2 ? 0 : 2; radius: 1
                        color: index === 2 ? Theme.paper : icon.ink
                        border.width: index === 2 ? 1 : 0; border.color: icon.ink
                    }
                }
            }
            Rectangle {
                visible: !icon.classic
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                width: 8; height: 1.5; radius: 1; color: icon.ink
            }
        }
    }
}
