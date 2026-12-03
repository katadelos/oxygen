pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQml.Models

FocusScope {
    id: root
    required property var categories
    required property string selected
    required property bool featuredSelected
    property bool searching: false
    signal chosen(string category)
    signal featuredChosen()

    implicitHeight: links.implicitHeight
    readonly property int moreIndex: categories.length + 2
    readonly property int currentIndex: {
        if (searching) return -1;
        if (featuredSelected) return 0;
        if (!selected) return 1;
        const index = categories.indexOf(selected);
        return index < 0 ? -1 : index + 2;
    }
    readonly property var shown: fittedChoices()
    readonly property var overflowCategories: categories.filter((category, index) => !shown.includes(index + 2))

    function title(index) {
        if (index === 0) return qsTr("Featured");
        if (index === 1) return qsTr("All apps");
        if (index === moreIndex) return qsTr("More") + " ▾";
        return categories[index - 2];
    }
    function choiceWidth(index) {
        return Math.ceil(metrics.advanceWidth(title(index))) + 8;
    }
    function fittedChoices() {
        const all = Array.from({length: moreIndex}, (_, index) => index);
        const cost = index => choiceWidth(index) + links.spacing;
        if (categories.length === 0 || all.reduce((sum, index) => sum + cost(index), -links.spacing) <= width)
            return all;

        const result = [0, 1];
        let remaining = width + links.spacing - cost(0) - cost(1) - cost(moreIndex);
        const reserveCurrent = currentIndex >= 2 && cost(currentIndex) <= remaining;
        if (reserveCurrent) remaining -= cost(currentIndex);
        for (let i = 2; i < moreIndex; ++i) {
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
        const link = choices.itemAt(index);
        if (link?.visible) {
            link.forceActiveFocus(Qt.TabFocusReason);
        } else if (link && index >= 2 && index < moreIndex) {
            const more = choices.itemAt(moreIndex);
            more.forceActiveFocus(Qt.TabFocusReason);
            overflowMenu.popup(more, 0, more.height);
            overflowMenu.currentIndex = overflowCategories.indexOf(categories[index - 2]);
        }
    }
    function moveFocus(index, step) {
        focusChoice(shown[Math.max(0, Math.min(shown.length - 1, shown.indexOf(index) + step))]);
    }

    FontMetrics {
        id: metrics
        font.family: Theme.body; font.pixelSize: Theme.labelSize; font.weight: Font.Medium
    }
    Flow {
        id: links
        width: parent.width; spacing: 12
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
                implicitWidth: root.choiceWidth(index); implicitHeight: 38
                horizontalPadding: 4; verticalPadding: 0
                text: root.title(index); font: metrics.font
                focusPolicy: Qt.StrongFocus; hoverEnabled: true
                Accessible.name: more ? qsTr("More categories") : text
                Accessible.role: more ? Accessible.Button : Accessible.PageTab
                Accessible.selectable: !more
                Accessible.selected: current
                onClicked: {
                    if (more) overflowMenu.popup(link, 0, height);
                    else if (index === 0) root.featuredChosen();
                    else root.chosen(index === 1 ? "" : root.categories[index - 2]);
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
                    color: link.current || link.hovered ? Theme.accent : Theme.secondary
                    verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter
                }
                background: Rectangle {
                    color: "transparent"; radius: Theme.radius
                    border.width: link.visualFocus ? 2 : 0; border.color: Theme.accent
                    Rectangle {
                        visible: link.current; color: Theme.accent; height: 2; radius: 1
                        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 4 }
                    }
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
                checked: !root.searching && !root.featuredSelected && root.selected === modelData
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
