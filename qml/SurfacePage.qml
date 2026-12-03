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
    readonly property int contentGutter: width < 640 ? 20 : Theme.pageGutter
    property Component headerAction
    property Component viewport
    function goBack() { oxygen.goBack(); }
    function showFocusedControl() {
        const item = root.Window.window?.activeFocusItem;
        let ancestor = item;
        while (ancestor && ancestor !== body) ancestor = ancestor.parent;
        if (!ancestor || item === body) return;
        const bounds = item.mapToItem(scroll.contentItem, 0, 0, item.width, item.height);
        let offset = scroll.contentY;
        if (bounds.y < offset + 6) offset = bounds.y - 6;
        else if (bounds.y + bounds.height > offset + scroll.height - 6)
            offset = Math.min(bounds.y - 6, bounds.y + bounds.height - scroll.height + 6);
        scroll.contentY = Math.max(0, Math.min(offset, scroll.contentHeight - scroll.height));
    }

    data: [
        Connections {
            enabled: !root.viewport
            target: root.Window.window
            function onActiveFocusItemChanged() { Qt.callLater(root.showFocusedControl); }
        },
        Flickable {
            id: scroll
            visible: !root.viewport
            anchors.fill: parent
            clip: true
            pixelAligned: true
            contentWidth: width
            contentHeight: page.implicitHeight + Theme.pageTop + 40
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            ColumnLayout {
                id: page
                width: Math.min(root.maxContentWidth, Math.max(0, scroll.width - 2 * root.contentGutter))
                x: root.contentGutter
                y: Theme.pageTop
                spacing: Theme.sectionGap
                Text {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.description
                    color: Theme.secondary; textFormat: Text.PlainText
                    font.family: Theme.body; font.weight: Font.Normal; font.pixelSize: Theme.bodySize
                    wrapMode: Text.WordWrap; lineHeight: 1.32
                }
                ColumnLayout {
                    id: body
                    Layout.fillWidth: true
                    spacing: Theme.sectionGap
                }
            }
        },
        Loader {
            anchors.fill: parent
            sourceComponent: root.viewport
        }
    ]
}
