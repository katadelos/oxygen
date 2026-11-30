import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    readonly property var state: oxygen.jobs.filler
    readonly property var device: oxygen.devices.current
    readonly property string problem: device.mountError || state.error
    readonly property bool ready: !oxygen.operation.status.running && device.storageReady && !device.mounting && !device.mountError
    readonly property bool fillerEnabled: oxygen.selection.fillerEnabled && !oxygen.devices.identityPending
    readonly property bool canCreate: ready && state.available && fillerEnabled && state.canFill
    readonly property bool canRemove: ready && state.available && state.managed
    readonly property string headline: {
        if (problem) return qsTr("Storage needs attention");
        if (device.mounting) return device.mountMessage;
        if (state.cancelling) return qsTr("Stopping…");
        if (state.busy) return state.action === App.Filler.Remove ? qsTr("Reclaiming storage") : qsTr("Creating filler files");
        if (state.cancelled) return qsTr("Storage preparation stopped");
        return state.finished ? state.summary || qsTr("Storage is ready") : "";
    }
    function size(bytes) { return bytes < 0 ? qsTr("Unavailable") : bytes >= 1000000000 ? (bytes / 1000000000).toFixed(2) + " GB" : Math.round(bytes / 1000000) + " MB"; }
    backLabel: oxygen.backSurface === App.Surface.Wizard ? qsTranslate("Main", "Back to setup") : qsTr("Home")
    title: qsTr("Manage filler files")
    description: root.fillerEnabled
        ? qsTr("Reserve space to block automatic updates, then reclaim it after unlocking.")
        : oxygen.selection.fillerDetail

    Timer {
        interval: 2000
        repeat: true
        triggeredOnStart: true
        running: root.visible && root.device.storageReady && !root.problem && !oxygen.operation.status.running
        onTriggered: oxygen.operation.runFiller(App.Filler.Inspect)
    }

    ColumnLayout {
        visible: root.state.available
        Layout.fillWidth: true
        spacing: 6
        Text {
            text: qsTr("%1 free").arg(root.size(root.state.freeBytes))
            font.family: Theme.body; font.pixelSize: Theme.bodySize
            color: Theme.ink
        }
        Text {
            visible: root.state.managed
            text: qsTr("%1 used by Oxygen filler files").arg(root.size(root.state.ownedBytes))
            font.family: Theme.body; font.pixelSize: Theme.bodySize
            color: Theme.secondary
        }
    }

    ColumnLayout {
        visible: root.headline.length > 0
        Layout.fillWidth: true
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ActivityIndicator {
                visible: root.device.mounting || (root.state.busy && root.state.action !== App.Filler.Create)
                running: visible
                implicitWidth: 24; implicitHeight: 24
            }
            Text {
                Layout.fillWidth: true
                text: root.headline
                font.family: Theme.display; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize
                color: root.problem ? Theme.error : Theme.ink
                wrapMode: Text.WordWrap; lineHeight: 1.3
                Accessible.name: text
            }
        }
        Text {
            Layout.fillWidth: true
            text: root.problem || (root.state.cancelling ? qsTr("Keep your Kindle connected while Oxygen finishes the current write.")
                : root.state.busy ? qsTr("Keep your Kindle connected. You can stop at any time.")
                : root.state.cancelled ? root.state.summary : "")
            visible: text.length > 0
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
            color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.4
        }
        TransferProgress { Layout.fillWidth: true }
        ActionButton {
            visible: root.state.busy
            text: root.state.cancelling ? qsTr("Stopping…") : qsTr("Stop")
            enabled: !root.state.cancelling
            onClicked: oxygen.operation.stop()
        }
        ActionButton {
            visible: !!root.problem
            text: qsTr("Try again")
            primary: true
            enabled: !oxygen.jobs.busy && (!!root.device.mountError || root.ready)
            onClicked: {
                if (root.device.mountError) oxygen.devices.refresh(true);
                else oxygen.operation.runFiller();
            }
        }
    }

    Text {
        visible: !root.headline
        Layout.fillWidth: true
        text: oxygen.developerMode || oxygen.simulated ? qsTr("Preview mode. Device writes are disabled.")
            : !root.state.available ? qsTr("Connect your Kindle with a USB data cable and make its storage available.")
            : root.fillerEnabled ? qsTr("Creating filler files clears downloaded updates and leaves about 70 MB free. Removing them clears updates and reclaims only the files Oxygen created.")
            : root.state.managed ? qsTr("Remove the filler files Oxygen created to reclaim storage. Downloaded updates are cleared automatically.")
            : qsTr("There are no Oxygen filler files to remove.")
        font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
        color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.4
    }

    RowLayout {
        visible: !root.state.busy && !root.problem
        Layout.fillWidth: true
        spacing: 12
        ActionButton {
            visible: root.fillerEnabled && (!root.state.managed || root.canCreate)
            text: qsTr("Create filler files")
            primary: root.canCreate
            enabled: root.canCreate && !oxygen.jobs.busy
            onClicked: oxygen.operation.runFiller(App.Filler.Create)
        }
        ActionButton {
            visible: root.state.managed
            text: qsTr("Remove filler files")
            primary: !root.canCreate
            enabled: root.canRemove && !oxygen.jobs.busy
            onClicked: oxygen.operation.runFiller(App.Filler.Remove)
        }
        Item { Layout.fillWidth: true }
    }
}
