pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    showBack: false
    title: qsTranslate("Sidebar", "Apps")
    readonly property var apps: oxygen.selection.tools
    readonly property bool hasTarget: !!platform || oxygen.selection.modelIdentified
    readonly property var browseApps: hasTarget ? apps.filter(app => app.available || app.compatibilityUnknown) : apps
    readonly property var featured: browseApps.filter(app => app.featuredOrder > 0)
        .sort((a, b) => a.featuredOrder - b.featuredOrder)
    readonly property var selectedIds: new Set(oxygen.selection.selectedTools)
    readonly property string platform: oxygen.selection.devicePlatform
    readonly property bool busy: !oxygen.operation.canSelectApps
    readonly property bool canUninstall: !!oxygen.jobs.agent.setupComplete && !!oxygen.jobs.agent.connected
    property bool featuredLanding: true
    property string category: ""
    property string query: ""
    signal searchRequested()
    property string inspectedId: ""
    readonly property var inspected: inspectedId ? apps.find(app => app.id === inspectedId) : null
    readonly property string searchTerm: query.trim().toLocaleLowerCase()
    readonly property bool showingFeatured: featuredLanding && !searchTerm
    readonly property bool showHero: showingFeatured && featured.length > 0
    readonly property var matches: {
        if (!searchTerm) return browseApps;
        const namePrefixes = [];
        const packagePrefixes = [];
        const others = [];
        for (const app of browseApps) {
            const name = app.name.toLocaleLowerCase();
            const id = app.id.toLocaleLowerCase();
            if (name.startsWith(searchTerm))
                namePrefixes.push(app);
            else if (id.startsWith(searchTerm))
                packagePrefixes.push(app);
            else if (name.includes(searchTerm) || id.includes(searchTerm)
                     || app.description.toLocaleLowerCase().includes(searchTerm))
                others.push(app);
        }
        return namePrefixes.concat(packagePrefixes, others);
    }
    readonly property var categories: {
        if (!hasTarget) return oxygen.selection.categories;
        const present = new Set();
        for (const app of browseApps) present.add(app.category);
        return oxygen.selection.categories.filter(category => present.has(category));
    }
    function appsForCategory(name) {
        if (name === null)
            return browseApps.filter(app => app.recommendedOrder > 0 && !app.featuredOrder)
                .sort((a, b) => a.recommendedOrder - b.recommendedOrder);
        return name ? matches.filter(app => app.category === name) : matches;
    }
    onCategoriesChanged: if (category && !categories.includes(category)) category = ""

    function openFeatured() {
        featuredLanding = true;
        category = "";
        query = "";
    }
    function browseCategory(name) {
        featuredLanding = false;
        category = name;
        query = "";
    }
    function showDetails(app) {
        if (app) inspectedId = app.id;
    }
    function selectApp(app) {
        if (app) oxygen.operation.setToolSelected(app.id, !selectedIds.has(app.id));
    }
    function requestUninstall(app, invoker) {
        const installedApp = apps.find(item => item.id === app?.id);
        if (!installedApp?.installed || !installedApp.removable || !canUninstall || busy) return;
        uninstallDialog.app = installedApp;
        uninstallDialog.session = oxygen.jobs.agent.session;
        uninstallDialog.openFrom(invoker);
    }

    headerAction: Component {
        RowLayout {
            spacing: root.width < 640 ? 7 : 11
            TextField {
                id: search
                objectName: "appSearch"
                implicitWidth: Math.max(130, Math.min(285, root.width * 0.32 - 42))
                implicitHeight: 36; leftPadding: 33; rightPadding: text.length ? 30 : 10
                text: root.query; onTextEdited: root.query = text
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
                Connections {
                    target: root
                    function onSearchRequested() { search.forceActiveFocus(Qt.ShortcutFocusReason); }
                }
                    onClicked: { root.query = ""; search.forceActiveFocus(); }
                }
                Shortcut {
                    sequences: [StandardKey.Find]
                    enabled: !detailsDialog.active && !devicePanel.active && !uninstallDialog.visible
                    onActivated: { search.forceActiveFocus(Qt.ShortcutFocusReason); search.selectAll(); }
                }
                Keys.onEscapePressed: root.query = ""
            }
            ActionButton {
                objectName: "appsDeviceButton"
                implicitHeight: 36; horizontalPadding: root.width < 640 ? 9 : 13
                primary: root.selectedIds.size > 0 || oxygen.operation.status.running
                text: oxygen.operation.status.running ? qsTr("Resume setup")
                    : root.selectedIds.size ? qsTr("Review (%1)").arg(root.selectedIds.size)
                    : oxygen.jobs.agent.setupComplete ? qsTr("Install apps") : qsTr("Device setup")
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
            Rectangle {
                id: railSurface
                anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                height: categoryRail.implicitHeight
                color: Theme.paper
                Rectangle {
                    anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                    height: 1; color: Theme.divider
                }
                BrowseCategories {
                    id: categoryRail
                    anchors.fill: parent
                    anchors.leftMargin: root.contentGutter; anchors.rightMargin: root.contentGutter
                    categories: root.categories; selected: root.category
                    featuredSelected: root.showingFeatured
                    searching: !!root.searchTerm
                    onFeaturedChosen: root.openFeatured()
                    onChosen: category => root.browseCategory(category)
                }
            }
            GridView {
                id: catalogue
                readonly property int columnSpacing: 32
                readonly property int minimumColumnWidth: 336
                readonly property real recommendationWidth: Math.min(width, 880)
                readonly property var requestedCategory: root.searchTerm ? "" : root.featuredLanding ? null : root.category
                property var displayedCategory: null
                readonly property bool featuredResults: displayedCategory === null
                readonly property var results: root.appsForCategory(displayedCategory)
                readonly property int columns: !featuredResults && width >= 2 * minimumColumnWidth + columnSpacing ? 2 : 1
                property real resultsOpacity: 1
                anchors.top: railSurface.bottom; anchors.bottom: parent.bottom
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: root.contentGutter; anchors.rightMargin: root.contentGutter
                clip: true; pixelAligned: true; boundsBehavior: Flickable.StopAtBounds
                cellWidth: Math.max(1, Math.floor(width / columns))
                cellHeight: Theme.appRowHeight
                model: results.length
                reuseItems: true
                onRequestedCategoryChanged: {
                    if (Theme.animate) categoryFade.restart();
                    else displayedCategory = requestedCategory;
                    Qt.callLater(showBeginning);
                }
                SequentialAnimation {
                    id: categoryFade
                    NumberAnimation { target: catalogue; property: "resultsOpacity"; to: 0; duration: 70; easing.type: Easing.InQuad }
                    ScriptAction { script: catalogue.displayedCategory = catalogue.requestedCategory }
                    NumberAnimation { target: catalogue; property: "resultsOpacity"; to: 1; duration: 135; easing.type: Easing.OutCubic }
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
                    anchors.top: parent.top; anchors.topMargin: railSurface.height
                    anchors.bottom: parent.bottom; anchors.right: parent.right
                    policy: ScrollBar.AsNeeded
                }
                header: Column {
                    id: gridHeader
                    width: catalogue.width
                    topPadding: 16; bottomPadding: 6; spacing: 12
                    Item {
                        id: heroSlot
                        width: parent.width
                        height: Math.round(banner.implicitHeight * reveal)
                        visible: reveal > 0; enabled: root.showHero; clip: true
                        property real reveal: root.showHero ? 1 : 0
                        Behavior on reveal {
                            enabled: Theme.animate
                            NumberAnimation { duration: 260; easing.type: Easing.InOutCubic }
                        }
                        FeaturedApp {
                            id: banner
                            width: parent.width
                            y: -Math.round((1 - heroSlot.reveal) * 16)
                            opacity: heroSlot.reveal
                            apps: root.featured; selectedIds: root.selectedIds; busy: root.busy
                            paused: !root.showHero || catalogue.moving
                                || catalogue.contentY >= gridHeader.y + heroSlot.y + heroSlot.height
                                || devicePanel.active || detailsDialog.active || uninstallDialog.visible
                            onSelectApp: app => root.selectApp(app)
                            onShowDetails: app => root.showDetails(app)
                        }
                    }
                    RowLayout {
                        visible: !catalogue.featuredResults || catalogue.results.length > 0
                        width: catalogue.featuredResults ? catalogue.recommendationWidth : parent.width
                        height: Math.max(32, implicitHeight); spacing: 10
                        opacity: catalogue.resultsOpacity
                        Text {
                            Layout.minimumWidth: 0
                            text: catalogue.featuredResults ? qsTr("Recommended apps")
                                : root.searchTerm ? qsTr("Search results") : catalogue.displayedCategory || qsTranslate("BrowseCategories", "All apps")
                            textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.ink
                            font.family: Theme.display; font.pixelSize: Theme.sectionSize
                            font.weight: Font.DemiBold; font.letterSpacing: -0.35
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            visible: !catalogue.featuredResults
                            text: catalogue.results.length.toLocaleString(Qt.locale(), "f", 0)
                            font.family: Theme.body; font.pixelSize: Theme.captionSize; color: Theme.secondary
                            Accessible.name: qsTr("%1 packages").arg(text)
                        }
                        Item { Layout.fillWidth: true }
                        ActionButton {
                            objectName: "viewAllApps"
                            visible: catalogue.featuredResults
                            text: qsTr("View all apps"); quiet: true; implicitHeight: 32
                            onClicked: {
                                if (keyboardActivation) categoryRail.focusChoice(1);
                                root.browseCategory("");
                            }
                        }
                    }
                    RowLayout {
                        visible: oxygen.selection.catalogLoading || !!oxygen.selection.catalogError
                        width: parent.width; spacing: 10
                        ActivityIndicator {
                            visible: oxygen.selection.catalogLoading; running: visible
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
                        visible: !catalogue.results.length && !oxygen.selection.catalogLoading
                            && (!catalogue.featuredResults || !root.showHero)
                            && (root.apps.length > 0 || !oxygen.selection.catalogError)
                        width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                        text: catalogue.featuredResults && root.browseApps.length ? qsTr("No featured apps available.")
                            : root.searchTerm ? qsTr("No packages match “%1”.").arg(root.query.trim())
                            : qsTr("No packages available.")
                        color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.bodySize
                    }
                }
                delegate: Item {
                    id: cell
                    required property int index
                    width: catalogue.cellWidth
                    height: catalogue.cellHeight
                    opacity: catalogue.resultsOpacity
                    AppRow {
                        id: row
                        x: catalogue.columns === 2 && cell.index % 2 ? catalogue.columnSpacing / 2 : 0
                        width: catalogue.featuredResults ? catalogue.recommendationWidth
                            : cell.width - (catalogue.columns === 2 ? catalogue.columnSpacing / 2 : 0)
                        height: parent.height
                        app: catalogue.results[cell.index]
                        selected: !!app && root.selectedIds.has(app.id)
                        busy: root.busy; showPlatforms: !root.platform
                        mixedCategories: !catalogue.displayedCategory
                        showDivider: cell.index + catalogue.columns < catalogue.results.length
                        onFocusEntered: catalogue.positionViewAtIndex(cell.index, GridView.Contain)
                        onShowDetails: root.showDetails(row.app)
                        onSelectApp: root.selectApp(row.app)
                    }
                }
                Connections {
                    target: root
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
            selectedIds: root.selectedIds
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
        active: !!root.inspectedId
        sourceComponent: AppDetails {
            app: root.inspected; devicePlatform: root.platform
            selected: root.selectedIds.has(root.inspectedId)
            busy: root.busy; canUninstall: root.canUninstall
            onSelectApp: root.selectApp(root.inspected)
            onUninstall: invoker => root.requestUninstall(root.inspected, invoker)
            onClosed: root.inspectedId = ""
        }
        onLoaded: (item as Dialog).open()
    }
    ConfirmDialog {
        id: uninstallDialog
        property var app: ({})
        property string session: ""
        title: qsTr("Uninstall %1?").arg(app.name || "")
        message: app.keepsReaderFiles
            ? qsTr("KOReader will be removed from your library. Its folder is kept in koreader-backup on your Kindle, including settings and reading history.")
            : qsTr("The app will be removed from your Kindle.")
        confirmText: qsTr("Uninstall")
        confirmEnabled: visible && root.canUninstall && !root.busy && oxygen.jobs.agent.session === session
            && root.apps.some(item => item.id === app.id && item.installed && item.removable)
        onAccepted: oxygen.operation.uninstallApp(app.id)
    }
}
