pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: row
    required property var app
    required property bool selected
    required property bool busy
    required property bool kindleConnected
    required property bool showPlatforms
    required property bool mixedCategories
    required property bool showDivider
    property bool prominent: false
    signal focusEntered()
    signal showDetails()
    signal selectApp()
    implicitHeight: prominent ? Theme.featuredAppRowHeight : Theme.appRowHeight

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
        Accessible.description: [row.summary, row.kindleConnected ? row.app?.reason : ""].filter(Boolean).join(". ")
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
            spacing: row.prominent ? 16 : 12
            AppTile { id: tile; app: row.app; size: row.prominent ? 56 : 40 }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                spacing: row.prominent ? 5 : 3
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: row.app?.name || ""; textFormat: Text.PlainText; elide: Text.ElideRight
                    color: Theme.ink; font.family: Theme.display
                    font.pixelSize: row.prominent ? Theme.sectionSize : Theme.keySize
                    font.weight: Font.DemiBold; font.letterSpacing: -0.25
                    Accessible.ignored: true
                }
                Text {
                    visible: !!row.summary; Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: row.summary; textFormat: Text.PlainText
                    color: Theme.secondary; font.family: Theme.body
                    font.pixelSize: row.prominent ? Theme.bodySize : Theme.captionSize
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    Accessible.ignored: true
                }
            }
        }
    }
    Item {
        id: actions
        anchors.right: parent.right; anchors.rightMargin: 5
        anchors.top: parent.top; anchors.bottom: parent.bottom
        width: Math.ceil(Math.max(64, metrics.advanceWidth(qsTr("Select")),
                                  metrics.advanceWidth(selectButton.selectedLabel),
                                  metrics.advanceWidth(qsTr("Installed"))))
            + selectButton.leftPadding + selectButton.rightPadding
        FontMetrics { id: metrics; font: selectButton.font }
        ActionButton {
            id: selectButton
            readonly property string selectedLabel: "✓ " + qsTr("Selected")
            visible: !!row.app && !row.app.installed && (row.app.available || row.selected)
            enabled: !row.busy
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: row.selected ? selectedLabel : qsTr("Select")
            quiet: true; horizontalPadding: 7; verticalPadding: 3; implicitHeight: 30
            implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
            baselineOffset: contentItem.y + contentItem.baselineOffset
            font.pixelSize: row.prominent ? Theme.labelSize : Theme.captionSize
            Accessible.name: row.selected ? qsTr("Deselect %1").arg(row.app?.name || "")
                : qsTr("Select %1 for installation").arg(row.app?.name || "")
            Accessible.checkable: true; Accessible.checked: row.selected
            onClicked: row.selectApp()
            onVisualFocusChanged: if (visualFocus) row.focusEntered()
        }
        Text {
            id: status
            visible: row.kindleConnected && !selectButton.visible && !!row.app
            anchors.right: parent.right; anchors.rightMargin: selectButton.rightPadding
            anchors.baseline: selectButton.baseline
            width: parent.width - selectButton.leftPadding - selectButton.rightPadding
            text: row.app?.installed ? qsTr("Installed") : qsTr("Availability unknown")
            textFormat: Text.PlainText; color: Theme.secondary
            font.family: Theme.body; font.pixelSize: selectButton.font.pixelSize
            horizontalAlignment: Text.AlignRight
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
        }
        Row {
            readonly property Item caption: status.visible ? status : selectButton
            visible: row.showPlatforms && !!row.app?.platforms?.length
            anchors.right: parent.right; anchors.rightMargin: selectButton.rightPadding - 5
            anchors.verticalCenter: caption.visible ? undefined : parent.verticalCenter
            anchors.top: caption.visible ? caption.bottom : undefined
            anchors.topMargin: selectButton.visible ? -selectButton.bottomPadding
                : Math.min(0, parent.height - status.y - status.height - height)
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
