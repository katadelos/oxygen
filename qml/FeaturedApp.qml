pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: hero
    required property var apps
    required property var selectedIds
    required property bool busy
    required property bool paused
    signal selectApp(var app)
    signal showDetails(var app)
    readonly property int inset: width < 640 ? 22 : 32
    readonly property var activeSlide: slides.currentItem
    readonly property Control focusedControl: hero.Window.window?.activeFocusItem as Control
    implicitHeight: Math.max(width < 640 ? 216 : 236, (activeSlide?.copyHeight || 0) + 2 * inset + 16)
    clip: true
    Accessible.role: Accessible.Grouping; Accessible.name: qsTr("Featured apps")

    function showSlide(index) {
        if (slides.count < 2) return;
        const target = (index + slides.count) % slides.count;
        if (slides.moving || Math.abs(target - slides.currentIndex) > 1) {
            slides.cancelFlick();
            slides.positionViewAtIndex(target, ListView.Beginning);
        }
        slides.currentIndex = target;
        if (advance.running) advance.restart();
    }
    Keys.onLeftPressed: showSlide(slides.currentIndex - 1)
    Keys.onRightPressed: showSlide(slides.currentIndex + 1)
    HoverHandler { id: pointer }
    Timer {
        id: advance
        interval: 7000; repeat: true
        running: Theme.animate && hero.visible && slides.count > 1 && !hero.paused && !pointer.hovered && !slides.moving
            && !(hero.activeFocus && hero.focusedControl?.visualFocus)
            && hero.Window.window?.visibility !== Window.Minimized
        onTriggered: hero.showSlide(slides.currentIndex + 1)
    }

    ListView {
        id: slides
        objectName: "featuredCarousel"
        anchors.fill: parent
        orientation: ListView.Horizontal; flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds; pixelAligned: true
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        preferredHighlightBegin: 0; preferredHighlightEnd: width
        highlightMoveDuration: Theme.animate ? 230 : 0; highlightMoveVelocity: -1
        interactive: count > 1; keyNavigationEnabled: false
        cacheBuffer: Math.max(0, Math.ceil(width))
        model: hero.apps.length
        onCurrentIndexChanged: {
            if (hero.activeFocus && hero.focusedControl?.visualFocus)
                pagination?.itemAt(currentIndex)?.forceActiveFocus(Qt.TabFocusReason);
        }
        delegate: Rectangle {
            id: slide
            required property int index
            readonly property var app: hero.apps[index]
            readonly property color shade: app?.heroColor || Theme.tint
            readonly property int copyHeight: copy.implicitHeight
            readonly property bool current: ListView.isCurrentItem
            readonly property bool selected: !!app && hero.selectedIds.has(app.id)
            width: slides.width; height: slides.height; color: shade
            Image {
                id: art
                property string loadedFor: ""
                anchors.fill: parent; source: slide.app?.heroImage || ""
                fillMode: Image.PreserveAspectFit
                horizontalAlignment: Image.AlignRight; verticalAlignment: Image.AlignVCenter
                asynchronous: true; Accessible.ignored: true
                retainWhileLoading: loadedFor !== "" && loadedFor === slide.app?.id
                onStatusChanged: if (status === Image.Ready) loadedFor = slide.app?.id || ""
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: slide.shade }
                    GradientStop { position: 0.35; color: Qt.alpha(slide.shade, art.status === Image.Ready ? 0.94 : 1) }
                    GradientStop { position: 0.68; color: Qt.alpha(slide.shade, 0) }
                    GradientStop { position: 1; color: art.status === Image.Ready ? "transparent" : Qt.darker(slide.shade, 1.07) }
                }
            }
            Loader {
                active: (art.status === Image.Null || art.status === Image.Error)
                    && (logo.status === Image.Null || logo.status === Image.Error) && !!slide.app
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right; anchors.rightMargin: hero.width * 0.12
                sourceComponent: AppTile {
                    app: slide.app; size: hero.width < 640 ? 68 : 88
                    outlined: true
                }
            }
            ColumnLayout {
                id: copy
                anchors.left: parent.left; anchors.leftMargin: hero.inset
                anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -6
                width: Math.min(510, slide.width * 0.59 - hero.inset)
                spacing: 7
                RowLayout {
                    Layout.fillWidth: true; spacing: hero.width < 640 ? 9 : 12
                    Image {
                        id: logo
                        property string loadedFor: ""
                        readonly property bool wordmark: status === Image.Ready && implicitWidth > implicitHeight * 2
                        readonly property int imageHeight: hero.width < 640 ? 34 : 44
                        visible: !!slide.app?.logoUrl && status !== Image.Error
                        Layout.preferredHeight: imageHeight
                        Layout.preferredWidth: implicitHeight > 0
                            ? Math.min(copy.width, imageHeight * implicitWidth / implicitHeight) : imageHeight
                        source: slide.app?.logoUrl || ""
                        sourceSize.height: Math.ceil(44 * Screen.devicePixelRatio)
                        retainWhileLoading: loadedFor !== "" && loadedFor === slide.app?.id
                        onStatusChanged: if (status === Image.Ready) loadedFor = slide.app?.id || ""
                        fillMode: Image.PreserveAspectFit; horizontalAlignment: Image.AlignLeft
                        Accessible.ignored: !wordmark; Accessible.role: Accessible.Heading
                        Accessible.name: slide.app?.name || ""
                    }
                    Text {
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        visible: !logo.wordmark
                        text: slide.app?.name || ""; textFormat: Text.PlainText
                        color: Theme.ink; font.family: Theme.display; font.weight: Font.DemiBold
                        font.pixelSize: hero.width < 640 ? 30 : 39; font.letterSpacing: -1.2
                        elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap
                        Accessible.role: Accessible.Heading
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: slide.app?.description || ""; textFormat: Text.PlainText
                    color: Theme.ink; font.family: Theme.body; font.pixelSize: Theme.bodySize
                    wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight; lineHeight: 1.14
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.topMargin: 7
                    spacing: 8
                    ActionButton {
                        objectName: slide.current ? "featuredSelect" : ""
                        visible: (!!slide.app?.available || slide.selected) && !slide.app.installed
                        enabled: !hero.busy; focusPolicy: slide.current || activeFocus ? Qt.StrongFocus : Qt.NoFocus
                        text: slide.selected ? qsTr("Selected") : qsTr("Select app")
                        primary: true; implicitHeight: 36; horizontalPadding: 15
                        Accessible.name: slide.selected ? qsTr("Deselect %1").arg(slide.app.name)
                            : qsTr("Select %1 for installation").arg(slide.app?.name || "")
                        onClicked: hero.selectApp(slide.app)
                    }
                    ActionButton {
                        objectName: slide.current ? "featuredDetails" : ""
                        text: qsTr("View details")
                        primary: !slide.selected && (slide.app?.installed || !slide.app?.available)
                        quiet: !primary; implicitHeight: 36
                        focusPolicy: slide.current || activeFocus ? Qt.StrongFocus : Qt.NoFocus
                        Accessible.name: qsTr("Details for %1").arg(slide.app?.name || "")
                        onClicked: hero.showDetails(slide.app)
                    }
                }
            }
        }
    }
    // Keep the photo and moving slides inside the hero's rounded outline.
    Rectangle {
        anchors.fill: parent; anchors.margins: -12
        radius: 24; color: "transparent"; border.width: 12; border.color: Theme.canvas
    }
    Rectangle {
        visible: slides.count > 1
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 7
        width: dots.implicitWidth + 6; height: 22
        radius: height / 2; color: Qt.alpha(Theme.paper, 0.8)
        Row {
            id: dots
            anchors.centerIn: parent
            Repeater {
                id: pagination
                model: slides.count
                delegate: Button {
                    id: dot
                    required property int index
                    readonly property bool current: index === slides.currentIndex
                    width: 21; height: 22; padding: 0
                    focusPolicy: Qt.StrongFocus; hoverEnabled: true
                    Accessible.name: qsTr("Show %1").arg(hero.apps[index]?.name || "")
                    Accessible.role: Accessible.RadioButton; Accessible.checked: current
                    Keys.onReturnPressed: click()
                    Keys.onEnterPressed: click()
                    onClicked: hero.showSlide(index)
                    background: Rectangle {
                        anchors.centerIn: parent; width: 16; height: 16; radius: 8; color: "transparent"
                        border.color: Theme.accent; border.width: dot.visualFocus ? 1 : 0
                    }
                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent; width: dot.current ? 8 : 6; height: width; radius: width / 2
                            color: dot.current ? Theme.accent : dot.hovered ? Theme.secondary : Theme.controlBorder
                        }
                    }
                }
            }
        }
    }
}
