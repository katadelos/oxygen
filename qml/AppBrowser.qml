import QtQml

QtObject {
    readonly property var apps: oxygen.selection.tools
    readonly property var selectedIds: new Set(oxygen.selection.selectedTools)
    readonly property string platform: oxygen.selection.devicePlatform
    readonly property bool hasTarget: !!platform || oxygen.selection.modelIdentified
    readonly property bool kindleConnected: oxygen.anyDeviceConnected
    readonly property bool busy: !oxygen.operation.canSelectApps
    readonly property bool canUninstall: oxygen.jobs.agent.setupComplete && oxygen.jobs.agent.connected

    property string inspectedId: ""
    readonly property var inspected: inspectedId ? apps.find(app => app.id === inspectedId) : null
    property string category: ""
    property string query: ""
    readonly property string searchTerm: query.trim().toLocaleLowerCase()
    readonly property bool searching: searchTerm.length > 0
    readonly property bool showingFeatured: !category && !searching
    readonly property bool showHero: showingFeatured && featured.length > 0

    readonly property var browseApps: hasTarget ? apps.filter(app => app.available || app.compatibilityUnknown) : apps
    readonly property var featured: browseApps.filter(app => app.featuredOrder > 0)
        .sort((a, b) => a.featuredOrder - b.featuredOrder)
    readonly property var categories: {
        if (!hasTarget) return oxygen.selection.categories;
        const present = new Set(browseApps.map(app => app.category));
        return oxygen.selection.categories.filter(name => present.has(name));
    }
    onCategoriesChanged: if (category && !categories.includes(category)) category = ""

    readonly property var results: {
        if (searching) return search(searchTerm);
        if (category) return browseApps.filter(app => app.category === category);
        return browseApps.filter(app => app.recommendedOrder > 0 && !app.featuredOrder)
            .sort((a, b) => a.recommendedOrder - b.recommendedOrder);
    }

    function search(term) {
        const namePrefixes = [];
        const packagePrefixes = [];
        const others = [];
        for (const app of browseApps) {
            const name = app.name.toLocaleLowerCase();
            const id = app.id.toLocaleLowerCase();
            if (name.startsWith(term))
                namePrefixes.push(app);
            else if (id.startsWith(term))
                packagePrefixes.push(app);
            else if (name.includes(term) || id.includes(term) || app.description.toLocaleLowerCase().includes(term))
                others.push(app);
        }
        return namePrefixes.concat(packagePrefixes, others);
    }

    function browseCategory(name) {
        category = name;
        query = "";
    }
    function showDetails(app) {
        if (app) inspectedId = app.id;
    }
    function selectApp(app) {
        if (app) oxygen.operation.setToolSelected(app.id, !selectedIds.has(app.id));
    }
    function removableApp(id) {
        if (busy || !canUninstall) return null;
        return apps.find(app => app.id === id && app.installed && app.removable);
    }
}
