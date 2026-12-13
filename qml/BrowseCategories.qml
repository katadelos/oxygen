pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQml.Models

FocusScope {
    id: root
    required property var categories
    required property string selected
    property bool searching: false
    signal chosen(string category)

    implicitHeight: links.implicitHeight
    readonly property int moreIndex: categories.length + 1
    readonly property int currentIndex: {
        if (searching) return -1;
        if (!selected) return 0;
        const index = categories.indexOf(selected);
        return index < 0 ? -1 : index + 1;
    }
    readonly property var widths: Array.from({length: choices.count}, (_, index) => choices.itemAt(index)?.implicitWidth || 0)
    readonly property var shown: {
        if (widths.length !== moreIndex + 1 || widths.includes(0)) return [0];
        const linksWidth = widths.slice(0, moreIndex).reduce((sum, w) => sum + w) + categories.length * links.spacing;
        if (!categories.length || linksWidth <= width)
            return Array.from({length: moreIndex}, (_, index) => index);
        return fitWithOverflow(width - widths[0] - widths[moreIndex] - links.spacing);
    }
    readonly property var overflowCategories: categories.filter((category, index) => !shown.includes(index + 1))

    function title(index) {
        if (index === 0) return qsTr("Featured");
        if (index === moreIndex) return qsTr("More") + " ▾";
        return categories[index - 1];
    }
    function fitWithOverflow(remaining) {
        const cost = index => widths[index] + links.spacing;
        const reserveCurrent = currentIndex > 0 && cost(currentIndex) <= remaining;
        if (reserveCurrent) remaining -= cost(currentIndex);

        const result = [0];
        for (let i = 1; i < moreIndex; ++i) {
            const needed = reserveCurrent && i === currentIndex ? 0 : cost(i);
            if (needed > remaining) continue;
            result.push(i);
            remaining -= needed;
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

    Row {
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
                implicitWidth: Math.ceil(implicitContentWidth) + leftPadding + rightPadding; implicitHeight: 32
                horizontalPadding: 12; verticalPadding: 0
                text: root.title(index)
                font.family: Theme.body; font.pixelSize: Theme.labelSize; font.weight: Font.Medium
                focusPolicy: Qt.StrongFocus; hoverEnabled: true
                Accessible.name: more ? qsTr("More categories") : text
                Accessible.role: more ? Accessible.Button : Accessible.PageTab
                Accessible.selectable: !more
                Accessible.selected: current
                onClicked: {
                    if (more) overflowMenu.toggleBelow(link);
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
    DropdownMenu {
        id: overflowMenu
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
            delegate: DropdownItem {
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
