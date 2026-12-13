import QtQuick
import Oxygen as App
import QtQuick.Layouts
import "Sizes.js" as Sizes

SurfacePage {
    id: root
    readonly property var fillerState: oxygen.jobs.filler
    readonly property var device: oxygen.devices.current
    readonly property string problem: device.mountError || fillerState.error
    readonly property bool ready: !oxygen.operation.status.running && device.storageReady && !device.mounting && !device.mountError
    readonly property bool fillerEnabled: oxygen.selection.fillerEnabled && !oxygen.devices.identityPending
    readonly property bool canCreate: ready && fillerState.available && fillerEnabled && fillerState.canFill
    readonly property bool canRemove: ready && fillerState.available && fillerState.managed
    readonly property string headline: {
        if (problem) return qsTr("Storage needs attention");
        if (device.mounting) return device.mountMessage;
        if (fillerState.cancelling) return qsTr("Stopping…");
        if (fillerState.busy) return fillerState.action === App.Filler.Remove ? qsTr("Reclaiming storage") : qsTr("Creating filler files");
        if (fillerState.cancelled) return qsTr("Storage preparation stopped");
        return fillerState.finished ? fillerState.summary || qsTr("Storage is ready") : "";
    }
    function size(bytes) {
        return bytes < 0 ? qsTr("Unavailable") : Sizes.storage(bytes, 2);
    }
    backLabel: oxygen.previousSurface === App.Surface.Wizard ? qsTranslate("Main", "Back to setup") : qsTr("Home")
    title: qsTr("Manage filler files")
    readonly property string purpose: root.fillerEnabled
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
        visible: root.headline.length > 0
        Layout.fillWidth: true
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ActivityIndicator {
                visible: root.device.mounting || (root.fillerState.busy && root.fillerState.action !== App.Filler.Create)
                implicitWidth: 24; implicitHeight: 24
            }
            Text {
                Layout.fillWidth: true
                text: root.headline
                font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: Theme.sectionSize
                color: root.problem ? Theme.error : Theme.ink
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.Heading
            }
        }
        Text {
            Layout.fillWidth: true
            text: {
                if (root.problem) return root.problem;
                if (root.fillerState.cancelling)
                    return qsTr("Keep your Kindle connected while Oxygen finishes the current write.");
                if (root.fillerState.busy) return qsTr("Keep your Kindle connected. You can stop at any time.");
                return root.fillerState.cancelled ? root.fillerState.summary : "";
            }
            visible: text.length > 0
            font.family: Theme.body; font.pixelSize: Theme.bodySize
            color: Theme.secondary; wrapMode: Text.WordWrap
            lineHeight: 22; lineHeightMode: Text.FixedHeight
        }
        TransferProgress { Layout.fillWidth: true }
        ActionButton {
            visible: root.fillerState.busy
            text: root.fillerState.cancelling ? qsTr("Stopping…") : qsTr("Stop")
            enabled: !root.fillerState.cancelling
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

    ColumnLayout {
        visible: !root.headline
        Layout.fillWidth: true
        Layout.maximumWidth: 590
        spacing: 8
        Text {
            visible: root.fillerState.available
            Layout.fillWidth: true
            text: qsTr("%1 free").arg(root.size(root.fillerState.freeBytes))
            font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: Theme.sectionSize
            color: Theme.ink; wrapMode: Text.WordWrap
            Accessible.role: Accessible.Heading
        }
        Text {
            visible: root.fillerState.available && root.fillerState.managed
            Layout.fillWidth: true
            text: qsTr("%1 used by Oxygen filler files").arg(root.size(root.fillerState.ownedBytes))
            font.family: Theme.body; font.pixelSize: Theme.labelSize
            color: Theme.secondary; wrapMode: Text.WordWrap
        }
        Text {
            visible: root.fillerState.available && text.length > 0
            Layout.fillWidth: true
            text: root.purpose
            font.family: Theme.body; font.pixelSize: Theme.bodySize
            color: Theme.ink; wrapMode: Text.WordWrap
            lineHeight: 22; lineHeightMode: Text.FixedHeight
        }
        Text {
            Layout.fillWidth: true
            text: {
                if (oxygen.developerMode || oxygen.simulated)
                    return qsTr("Preview mode. Device writes are disabled.");
                if (!root.fillerState.available)
                    return qsTr("Connect your Kindle with a USB data cable and make its storage available.");
                if (root.fillerEnabled)
                    return qsTr("Creating filler files clears downloaded updates and leaves about 70 MB free. Removing them clears updates and reclaims only the files Oxygen created.");
                if (root.fillerState.managed)
                    return qsTr("Remove the filler files Oxygen created to reclaim storage. Downloaded updates are cleared automatically.");
                return qsTr("There are no Oxygen filler files to remove.");
            }
            font.family: Theme.body; font.pixelSize: Theme.bodySize
            color: Theme.secondary; wrapMode: Text.WordWrap
            lineHeight: 22; lineHeightMode: Text.FixedHeight
        }
    }

    RowLayout {
        visible: !root.fillerState.busy && !root.problem
        Layout.fillWidth: true
        spacing: 12
        ActionButton {
            visible: root.fillerEnabled && (!root.fillerState.managed || root.canCreate)
            text: qsTr("Create filler files")
            primary: root.canCreate
            enabled: root.canCreate && !oxygen.jobs.busy
            onClicked: oxygen.operation.runFiller(App.Filler.Create)
        }
        ActionButton {
            visible: root.fillerState.managed
            text: qsTr("Remove filler files")
            primary: !root.canCreate
            enabled: root.canRemove && !oxygen.jobs.busy
            onClicked: oxygen.operation.runFiller(App.Filler.Remove)
        }
        Item { Layout.fillWidth: true }
    }
}
