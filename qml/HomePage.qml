pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    showBack: false
    title: qsTranslate("Sidebar", "Apps")
    signal searchRequested()

    AppBrowser { id: browser }

    headerAction: Component {
        RowLayout {
            spacing: root.width < 640 ? 7 : 11
            TextField {
                id: search
                objectName: "appSearch"
                implicitWidth: Math.max(130, Math.min(285, root.width * 0.32 - 42))
                implicitHeight: 36; leftPadding: 33; rightPadding: text.length ? 30 : 10
                text: browser.query; onTextEdited: browser.query = text
                placeholderText: qsTr("Search apps")
                color: Theme.ink; placeholderTextColor: Theme.secondary
                font.family: Theme.body; font.pixelSize: Theme.labelSize; selectByMouse: true
                Accessible.name: qsTr("Search apps and packages")
                background: Rectangle {
                    radius: Theme.radius; color: Theme.canvas
                    border.color: search.activeFocus ? Theme.accent : Theme.border
                    border.width: search.activeFocus ? 2 : 1
                }
                Item {
                    anchors.left: parent.left; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14; Accessible.ignored: true
                    Rectangle {
                        width: 10; height: 10; radius: 5; color: "transparent"
                        border.color: Theme.secondary; border.width: 1.5
                    }
                    Rectangle {
                        x: 8; y: 10; width: 6; height: 1.5; radius: 1
                        rotation: 45; color: Theme.secondary
                    }
                }
                ActionButton {
                    anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                    visible: search.text.length > 0
                    implicitWidth: 24; implicitHeight: 25; horizontalPadding: 0; verticalPadding: 0
                    quiet: true; text: "×"; font.pixelSize: 18
                    Accessible.name: qsTr("Clear search")
                    onClicked: { browser.query = ""; search.forceActiveFocus(); }
                }
                Shortcut {
                    sequences: [StandardKey.Find]
                    enabled: !detailsDialog.active && !devicePanel.active && !uninstallDialog.visible
                    onActivated: { search.forceActiveFocus(Qt.ShortcutFocusReason); search.selectAll(); }
                }
                Keys.onEscapePressed: browser.query = ""
                Connections {
                    target: root
                    function onSearchRequested() { search.forceActiveFocus(Qt.ShortcutFocusReason); }
                }
            }
            ActionButton {
                objectName: "appsDeviceButton"
                implicitHeight: 36; horizontalPadding: root.width < 640 ? 9 : 13
                primary: browser.selectedIds.size > 0 || oxygen.operation.status.running
                text: {
                    if (oxygen.operation.status.running) return qsTr("Resume setup");
                    if (browser.selectedIds.size) return qsTr("Review (%1)").arg(browser.selectedIds.size);
                    return oxygen.jobs.agent.setupComplete ? qsTr("Install apps") : qsTr("Device setup");
                }
                onClicked: {
                    if (oxygen.operation.status.running) oxygen.startUnlock();
                    else devicePanel.active = true;
                }
            }
        }
    }

    viewport: Component {
        Item {
            id: viewportItem
            BrowseCategories {
                id: categoryRail
                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                anchors.leftMargin: root.contentGutter; anchors.rightMargin: root.contentGutter
                anchors.topMargin: 14
                categories: browser.categories; selected: browser.category
                searching: browser.searching
                onChosen: category => browser.browseCategory(category)
            }
            GridView {
                id: catalogue
                readonly property int columnSpacing: 32
                readonly property int minimumColumnWidth: 336
                readonly property real recommendationWidth: Math.min(width, 880)
                readonly property int columns: !browser.showingFeatured && width >= 2 * minimumColumnWidth + columnSpacing ? 2 : 1
                property real resultsOpacity: 1
                anchors.top: categoryRail.bottom; anchors.topMargin: 10; anchors.bottom: parent.bottom
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: root.contentGutter; anchors.rightMargin: root.contentGutter
                clip: true; pixelAligned: true; boundsBehavior: Flickable.StopAtBounds
                cellWidth: Math.max(1, Math.floor(width / columns))
                cellHeight: browser.showingFeatured ? Theme.featuredAppRowHeight : Theme.appRowHeight
                model: browser.results
                reuseItems: true
                NumberAnimation on resultsOpacity {
                    id: revealResults
                    running: false; from: 0.45; to: 1; duration: 155; easing.type: Easing.OutCubic
                }
                function showBeginning() {
                    const headerColumn = headerItem as Column;
                    headerColumn?.forceLayout();
                    forceLayout();
                    positionViewAtBeginning();
                }
                Component.onCompleted: Qt.callLater(showBeginning)
                ScrollBar.vertical: ScrollBar {
                    parent: viewportItem
                    anchors.top: parent.top; anchors.topMargin: catalogue.y
                    anchors.bottom: parent.bottom; anchors.right: parent.right
                    policy: ScrollBar.AsNeeded
                }
                header: Column {
                    id: gridHeader
                    width: catalogue.width
                    topPadding: 4; bottomPadding: 6; spacing: 18
                    Item {
                        id: heroSlot
                        width: parent.width
                        height: Math.round(banner.implicitHeight * reveal)
                        visible: reveal > 0; enabled: browser.showHero; clip: true
                        property real reveal: browser.showHero ? 1 : 0
                        Behavior on reveal {
                            enabled: Theme.animate
                            NumberAnimation { duration: 260; easing.type: Easing.InOutCubic }
                        }
                        FeaturedApp {
                            id: banner
                            width: parent.width
                            y: -Math.round((1 - heroSlot.reveal) * 16)
                            opacity: heroSlot.reveal
                            apps: browser.featured; selectedIds: browser.selectedIds; busy: browser.busy
                            paused: !browser.showHero || catalogue.moving
                                || catalogue.contentY >= gridHeader.y + heroSlot.y + heroSlot.height
                                || devicePanel.active || detailsDialog.active || uninstallDialog.visible
                            onSelectApp: app => browser.selectApp(app)
                            onShowDetails: app => browser.showDetails(app)
                        }
                    }
                    RowLayout {
                        visible: !browser.showingFeatured || browser.results.length > 0
                        width: parent.width
                        height: Math.max(32, implicitHeight); spacing: 10
                        opacity: catalogue.resultsOpacity
                        Text {
                            Layout.minimumWidth: 0
                            text: browser.searching ? qsTr("Search results")
                                : browser.category || qsTr("Recommended apps")
                            textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.ink
                            font.family: Theme.display; font.pixelSize: Theme.sectionSize
                            font.weight: Font.DemiBold; font.letterSpacing: -0.35
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            visible: !browser.showingFeatured
                            text: browser.results.length.toLocaleString(Qt.locale(), "f", 0)
                            font.family: Theme.body; font.pixelSize: Theme.captionSize; color: Theme.secondary
                            Accessible.name: qsTr("%1 packages").arg(text)
                        }
                        Item { Layout.fillWidth: true }
                    }
                    RowLayout {
                        visible: oxygen.selection.catalogLoading || !!oxygen.selection.catalogError
                        width: parent.width; spacing: 10
                        ActivityIndicator {
                            visible: oxygen.selection.catalogLoading
                            implicitWidth: 18; implicitHeight: 18
                        }
                        Text {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            text: oxygen.selection.catalogError || qsTr("Loading package feeds…")
                            textFormat: Text.PlainText; color: Theme.secondary; wrapMode: Text.Wrap
                            font.family: Theme.body; font.pixelSize: Theme.labelSize
                        }
                        ActionButton {
                            visible: !!oxygen.selection.catalogError && !oxygen.selection.catalogLoading
                            text: qsTr("Try again")
                            onClicked: oxygen.selection.refreshCatalog()
                        }
                    }
                    Text {
                        visible: !browser.results.length && !oxygen.selection.catalogLoading
                            && !browser.showHero
                            && (browser.apps.length > 0 || !oxygen.selection.catalogError)
                        width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: browser.showingFeatured && browser.browseApps.length ? qsTr("No featured apps available.")
                            : browser.searchTerm ? qsTr("No packages match “%1”.").arg(browser.query.trim())
                            : qsTr("No packages available.")
                        color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.bodySize
                    }
                }
                delegate: Item {
                    id: cell
                    required property int index
                    required property var modelData
                    width: catalogue.cellWidth
                    height: catalogue.cellHeight
                    opacity: catalogue.resultsOpacity
                    AppRow {
                        id: row
                        x: catalogue.columns === 2 && cell.index % 2 ? catalogue.columnSpacing / 2 : 0
                        width: browser.showingFeatured ? catalogue.recommendationWidth
                            : cell.width - (catalogue.columns === 2 ? catalogue.columnSpacing / 2 : 0)
                        height: parent.height
                        app: cell.modelData
                        prominent: browser.showingFeatured
                        selected: !!app && browser.selectedIds.has(app.id)
                        busy: browser.busy; kindleConnected: browser.kindleConnected
                        showPlatforms: !browser.kindleConnected || !browser.platform
                        mixedCategories: browser.searching || browser.showingFeatured
                        showDivider: cell.index + catalogue.columns < browser.results.length
                        onFocusEntered: catalogue.positionViewAtIndex(cell.index, GridView.Contain)
                        onShowDetails: browser.showDetails(row.app)
                        onSelectApp: browser.selectApp(row.app)
                    }
                }
                Connections {
                    target: browser
                    function onCategoryChanged() {
                        if (Theme.animate) revealResults.restart();
                        Qt.callLater(catalogue.showBeginning);
                    }
                    function onShowHeroChanged() { Qt.callLater(catalogue.showBeginning); }
                    function onSearchTermChanged() { Qt.callLater(catalogue.showBeginning); }
                }
            }
        }
    }

    Loader {
        id: devicePanel
        active: false
        sourceComponent: AppsDevicePanel {
            property bool focusSearchOnClose: false
            selectedIds: browser.selectedIds
            onBrowseRequested: focusSearchOnClose = true
            onClosed: {
                if (focusSearchOnClose) Qt.callLater(root.searchRequested);
                devicePanel.active = false;
            }
        }
        onLoaded: (item as Dialog).open()
    }
    Loader {
        id: detailsDialog
        active: !!browser.inspectedId
        sourceComponent: AppDetails {
            app: browser.inspected; devicePlatform: browser.platform
            kindleConnected: browser.kindleConnected
            selected: browser.selectedIds.has(browser.inspectedId)
            busy: browser.busy; canUninstall: browser.canUninstall
            onSelectApp: browser.selectApp(browser.inspected)
            onUninstall: invoker => uninstallDialog.request(browser.inspectedId, invoker)
            onClosed: browser.inspectedId = ""
        }
        onLoaded: (item as Dialog).open()
    }
    ConfirmDialog {
        id: uninstallDialog
        property var app: ({})
        property string session: ""
        function request(id, invoker) {
            const installedApp = browser.removableApp(id);
            if (!installedApp) return;
            app = installedApp;
            session = oxygen.jobs.agent.session;
            openFrom(invoker);
        }
        title: qsTr("Uninstall %1?").arg(app.name || "")
        message: app.keepsReaderFiles
            ? qsTr("KOReader will be removed from your library. Its folder is kept in koreader-backup on your Kindle, including settings and reading history.")
            : qsTr("The app will be removed from your Kindle.")
        confirmText: qsTr("Uninstall")
        confirmEnabled: visible && oxygen.jobs.agent.session === session && !!browser.removableApp(app.id)
        onAccepted: oxygen.operation.uninstallApp(app.id)
    }
}
