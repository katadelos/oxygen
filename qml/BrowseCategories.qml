pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models

FocusScope {
    id: root
    required property var categories
    required property string selected
    property bool searching: false
    signal chosen(string category)

    implicitHeight: links.implicitHeight
    readonly property int featureGap: 12
    readonly property int pillPadding: 12
    readonly property int moreIndex: categories.length + 1
    readonly property int currentIndex: {
        if (searching) return -1;
        if (!selected) return 0;
        const index = categories.indexOf(selected);
        return index < 0 ? -1 : index + 1;
    }
    readonly property var widths: Array.from({length: moreIndex + 1},
        (_, index) => Math.ceil(metrics.advanceWidth(title(index))) + 2 * pillPadding)
    readonly property var shown: fittedChoices()
    readonly property var overflowCategories: categories.filter((category, index) => !shown.includes(index + 1))

    function title(index) {
        if (index === 0) return qsTr("Featured");
        if (index === moreIndex) return qsTr("More") + " ▾";
        return categories[index - 1];
    }
    function fittedChoices() {
        const all = Array.from({length: moreIndex}, (_, index) => index);
        const cost = index => widths[index] + links.spacing;
        if (!categories.length || all.reduce((sum, index) => sum + cost(index), featureGap - links.spacing) <= width)
            return all;

        const result = [0];
        let remaining = width - widths[0] - featureGap - cost(moreIndex);
        const reserveCurrent = currentIndex > 0 && cost(currentIndex) <= remaining;
        if (reserveCurrent) remaining -= cost(currentIndex);
        for (let i = 1; i < moreIndex; ++i) {
            if (reserveCurrent && i === currentIndex) result.push(i);
            else if (cost(i) <= remaining) {
                result.push(i);
                remaining -= cost(i);
            }
        }
        result.push(moreIndex);
        return result;
    }
    function focusChoice(index) {
        choices.itemAt(index)?.forceActiveFocus(Qt.TabFocusReason);
    }
    function moveFocus(index, step) {
        focusChoice(shown[Math.max(0, Math.min(shown.length - 1, shown.indexOf(index) + step))]);
    }

    FontMetrics {
        id: metrics
        font.family: Theme.body; font.pixelSize: Theme.labelSize; font.weight: Font.Medium
    }
    RowLayout {
        id: links
        anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        Repeater {
            id: choices
            model: root.moreIndex + 1
            delegate: Button {
                id: link
                required property int index
                readonly property bool more: index === root.moreIndex
                readonly property bool current: root.currentIndex >= 0 && (index === root.currentIndex
                    || (more && !root.shown.includes(root.currentIndex)))
                visible: root.shown.includes(index)
                Layout.rightMargin: index === 0 && root.categories.length ? root.featureGap : 0
                implicitWidth: root.widths[index] || 0; implicitHeight: 32
                horizontalPadding: root.pillPadding; verticalPadding: 0
                text: root.title(index); font: metrics.font
                focusPolicy: Qt.StrongFocus; hoverEnabled: true
                Accessible.name: more ? qsTr("More categories") : text
                Accessible.role: more ? Accessible.Button : Accessible.PageTab
                Accessible.selectable: !more
                Accessible.selected: current
                onClicked: {
                    if (more) overflowMenu.popup(link, 0, height);
                    else root.chosen(index === 0 ? "" : root.categories[index - 1]);
                }
                Keys.onLeftPressed: root.moveFocus(index, -1)
                Keys.onRightPressed: root.moveFocus(index, 1)
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                        root.focusChoice(event.key === Qt.Key_Home ? 0 : root.shown[root.shown.length - 1]);
                        event.accepted = true;
                    } else if (more && event.key === Qt.Key_Down) {
                        click();
                        event.accepted = true;
                    }
                }
                contentItem: Text {
                    text: link.text; textFormat: Text.PlainText; font: link.font
                    color: link.current ? Theme.paper : Theme.secondary
                    verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
                }
                background: ControlBackground {
                    targetControl: link; radius: height / 2
                    baseColor: link.current ? Theme.accent : Theme.control
                    hoverColor: link.current ? Qt.darker(Theme.accent, 1.08) : Theme.pressed
                    pressedColor: link.current ? Qt.darker(Theme.accent, 1.16) : Theme.border
                }
            }
        }
    }
    Menu {
        id: overflowMenu
        popupType: Popup.Item
        margins: 8
        width: {
            let widestItem = 0;
            for (let i = 0; i < count; ++i)
                widestItem = Math.max(widestItem, itemAt(i)?.implicitWidth || 0);
            const viewport = Overlay.overlay?.width || root.width;
            return Math.min(Math.ceil(widestItem + leftPadding + rightPadding),
                            Math.max(0, viewport - 2 * margins));
        }
        property string pendingCategory: ""
        function finishSelection() {
            if (!pendingCategory) return;
            const category = pendingCategory;
            pendingCategory = "";
            Qt.callLater(root.chosen, category);
        }
        onClosed: finishSelection()
        Instantiator {
            model: root.overflowCategories
            delegate: MenuItem {
                required property string modelData
                text: modelData; checkable: true
                checked: !root.searching && root.selected === modelData
                onTriggered: {
                    overflowMenu.pendingCategory = modelData;
                    if (overflowMenu.visible) overflowMenu.close();
                    else overflowMenu.finishSelection();
                }
            }
            onObjectAdded: (index, item) => overflowMenu.insertItem(index, item)
            onObjectRemoved: (index, item) => overflowMenu.removeItem(item)
        }
    }
}
