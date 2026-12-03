pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: row
    required property var app
    required property bool selected
    required property bool busy
    required property bool showPlatforms
    required property bool mixedCategories
    required property bool showDivider
    signal focusEntered()
    signal showDetails()
    signal selectApp()
    implicitHeight: Theme.appRowHeight

    function comparable(text) {
        return (text || "").trim().toLocaleLowerCase().replace(/[\s_-]+/g, " ").replace(/[.!]+$/, "");
    }
    readonly property string summary: {
        if (!app) return "";
        const description = (app.description || "").trim();
        const key = comparable(description);
        const name = comparable(app.name);
        const id = comparable(app.id);
        const category = comparable(app.category);
        if (key && key !== name && key !== id && key !== category) return description;
        return mixedCategories && category && category !== name && category !== id ? app.category : "";
    }

    HoverHandler { id: rowHover }
    ItemDelegate {
        id: details
        anchors.fill: parent
        leftPadding: 6; rightPadding: actions.width + 16
        topPadding: 5; bottomPadding: 5
        focusPolicy: Qt.StrongFocus
        Accessible.name: qsTr("Details for %1").arg(row.app?.name || "")
        Accessible.description: [row.summary, row.app?.reason].filter(Boolean).join(". ")
        onClicked: row.showDetails()
        onVisualFocusChanged: if (visualFocus) row.focusEntered()
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        background: Rectangle {
            anchors.fill: parent; anchors.margins: 1; radius: Theme.radius
            color: details.down ? Theme.pressed : rowHover.hovered ? Theme.control : "transparent"
            border.width: details.visualFocus ? 2 : 0; border.color: Theme.accent
        }
        contentItem: RowLayout {
            id: identity
            spacing: 12
            AppTile { id: tile; app: row.app }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: 3
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: row.app?.name || ""; textFormat: Text.PlainText; elide: Text.ElideRight
                    color: Theme.ink; font.family: Theme.display; font.pixelSize: Theme.keySize
                    font.weight: Font.DemiBold; font.letterSpacing: -0.25
                    Accessible.ignored: true
                }
                Text {
                    visible: !!row.summary; Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: row.summary; textFormat: Text.PlainText
                    color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.captionSize
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    Accessible.ignored: true
                }
            }
        }
    }
    ColumnLayout {
        id: actions
        anchors.right: parent.right; anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        spacing: 1
        ActionButton {
            id: selectButton
            readonly property string selectedLabel: "✓ " + qsTr("Selected")
            visible: !!row.app && !row.app.installed && (row.app.available || row.selected)
            enabled: !row.busy
            Layout.alignment: Qt.AlignHCenter
            text: row.selected ? selectedLabel : qsTr("Select")
            quiet: true; horizontalPadding: 7; verticalPadding: 3; implicitHeight: 30
            implicitWidth: Math.ceil(Math.max(metrics.advanceWidth(qsTr("Select")),
                                               metrics.advanceWidth(selectedLabel))) + leftPadding + rightPadding
            font.pixelSize: Theme.captionSize
            Accessible.name: row.selected ? qsTr("Deselect %1").arg(row.app?.name || "")
                : qsTr("Select %1 for installation").arg(row.app?.name || "")
            Accessible.checkable: true; Accessible.checked: row.selected
            onClicked: row.selectApp()
            onVisualFocusChanged: if (visualFocus) row.focusEntered()
            FontMetrics { id: metrics; font: selectButton.font }
        }
        Text {
            visible: !selectButton.visible && !!row.app
            Layout.alignment: Qt.AlignHCenter; Layout.maximumWidth: Math.min(120, row.width * 0.3)
            text: row.app?.installed ? qsTr("Installed") : qsTr("Availability unknown")
            textFormat: Text.PlainText; color: Theme.secondary
            font.family: Theme.body; font.pixelSize: Theme.captionSize
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
        }
        Row {
            visible: row.showPlatforms && !!row.app?.platforms?.length
            Layout.alignment: Qt.AlignHCenter
            readonly property PlatformDot hoveredDot: visible && pointer.hovered
                ? childAt(pointer.point.position.x, pointer.point.position.y) as PlatformDot : null
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTranslate("AppDetails", "Kindle platforms")
            HoverHandler { id: pointer }
            ToolTip.delay: 250
            onHoveredDotChanged: {
                if (hoveredDot) ToolTip.show(hoveredDot.platform);
                else ToolTip.hide();
            }
            PlatformDot { platform: "kindle5"; markerColor: "#b57824" }
            PlatformDot { platform: "kindlepw2"; markerColor: "#23816e" }
            PlatformDot { platform: "kindlehf"; markerColor: "#6c60a7" }
        }
    }
    Rectangle {
        visible: row.showDivider
        anchors.left: parent.left; anchors.leftMargin: details.leftPadding + tile.size + identity.spacing
        anchors.right: parent.right; anchors.bottom: parent.bottom
        height: 1; color: Theme.divider; Accessible.ignored: true
    }

    component PlatformDot: Item {
        id: dot
        required property string platform
        required property color markerColor
        visible: row.app?.platforms?.includes(platform) ?? false
        width: 17; height: 17
        Accessible.role: Accessible.StaticText; Accessible.name: platform
        Rectangle {
            anchors.centerIn: parent; width: 7; height: width; radius: width / 2
            color: dot.markerColor; Accessible.ignored: true
        }
    }
}
