import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    readonly property var downloads: oxygen.jobs.downloads
    readonly property bool anyConnected: oxygen.devices.devices.length > 0
    readonly property bool connected: oxygen.deviceConnected
    readonly property bool hasModel: (connected || !!oxygen.retainedDevice) && !!oxygen.selection.modelIdentified
    readonly property bool hasFirmware: (connected || !!oxygen.retainedDevice) && !!oxygen.selection.firmware
    readonly property bool management: !!oxygen.jobs.agent.setupComplete && !oxygen.operation.status.running
    readonly property bool inProgress: oxygen.operation.status.running
    readonly property bool managementBusy: oxygen.jobs.busy
    readonly property bool invalid: !management && connected && hasFirmware
        && (!oxygen.selection.firmwareValid || (hasModel && (!oxygen.selection.compatible || !oxygen.selection.nativeSetup)))
    readonly property bool mounting: !!oxygen.devices.current.mounting
    readonly property bool waitingForStorage: oxygen.devices.identityPending && !oxygen.jobs.agent.connected
    readonly property string mountError: oxygen.devices.current.mountError || ""
    readonly property string managementError: oxygen.operation.management.error || oxygen.jobs.agent.error || ""
    readonly property var apps: oxygen.selection.tools
    readonly property int selectedCount: apps.filter(app => app.selected).length
    showBack: false
    transitionKey: management ? "management" : "apps"
    title: management ? qsTr("Your Kindle apps") : qsTr("Apps for your Kindle")
    description: management ? ""
        : qsTr("Pick your apps. Oxygen will guide you through setting up your device.")
    maxContentWidth: 960

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: deviceInfo.implicitHeight + 36
        radius: 12
        color: "#f6f6f4"
        RowLayout {
            id: deviceInfo
            anchors.fill: parent; anchors.margins: 18
            spacing: 18
            Rectangle {
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: 36; implicitHeight: 46
                radius: 5; color: "transparent"
                border.width: 1.5; border.color: root.connected ? Theme.ink : "#aaaaa5"
                Rectangle {
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                    anchors.margins: 5; height: 30
                    radius: 1; color: root.connected ? "#dddfd8" : "#e8e8e4"
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter; y: 39
                    width: 8; height: 2; radius: 1
                    color: root.connected ? Theme.ink : "#aaaaa5"
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 5
                Text {
                    Layout.fillWidth: true
                    text: root.hasModel ? oxygen.selection.deviceName
                        : root.connected ? qsTr("Your Kindle")
                        : root.anyConnected ? qsTr("Choose your Kindle") : qsTr("Connect your Kindle")
                    font.family: Theme.display; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize
                    color: Theme.ink; wrapMode: Text.WordWrap
                    Accessible.role: Accessible.Heading
                }
                Text {
                    Layout.fillWidth: true
                    text: {
                        if (root.mountError) return root.mountError;
                        if (root.waitingForStorage && oxygen.retainedDevice) return qsTranslate("AppView", "Waiting for your Kindle’s storage…");
                        if (root.mounting) return oxygen.devices.current.mountMessage;
                        if (root.management) {
                            return oxygen.jobs.agent.connected
                                ? qsTr("Connected to Oxygen · Firmware %1").arg(oxygen.selection.firmware)
                                : qsTr("Open Oxygen in your Kindle library, then connect its USB cable to manage apps.");
                        }
                        if (!root.connected) {
                            return root.anyConnected ? qsTr("Choose the connected device you want to set up.")
                                : qsTr("Use a USB data cable. Your device will appear here automatically.");
                        }
                        if (root.hasFirmware) return qsTr("Firmware %1").arg(oxygen.selection.firmware);
                        if (oxygen.firmwareEntryAllowed) return oxygen.compatibilityDetail;
                        return oxygen.devices.current.status || qsTr("Waiting for firmware. Make your Kindle’s storage available over USB.");
                    }
                    font.family: Theme.body; font.pixelSize: Theme.captionSize
                    color: root.mountError ? Theme.error : Theme.secondary
                    wrapMode: Text.WordWrap; lineHeight: 1.35
                }
            }
            ActivityIndicator {
                visible: root.mounting || root.waitingForStorage
                running: visible
                implicitWidth: 22; implicitHeight: 22
            }
            ActionButton {
                visible: root.mountError.length > 0
                text: qsTr("Try again")
                onClicked: oxygen.devices.refresh(true)
            }
            ActionButton {
                visible: root.connected
                text: qsTr("About device")
                onClicked: oxygen.surface = App.Surface.Device
            }
            ActionButton {
                visible: root.management && oxygen.jobs.agent.connected
                enabled: !root.managementBusy
                text: qsTr("Disconnect")
                onClicked: oxygen.operation.disconnect()
            }
        }
    }

    FormPicker {
        visible: oxygen.devices.devices.length > 1
        enabled: !root.managementBusy && !oxygen.jobs.agent.connected
        Layout.fillWidth: true
        implicitHeight: Theme.controlHeight
        model: oxygen.devices.devices.map(function(device) {
            const known = device.modelId && oxygen.selection.devices.find(entry => entry.id === device.modelId);
            return {id: device.id, label: known?.label || device.name || qsTr("Kindle")};
        })
        textRole: "label"; valueRole: "id"
        currentValue: oxygen.devices.current.id
        displayText: currentIndex < 0 ? qsTr("Choose a connected Kindle") : currentText
        onActivated: oxygen.devices.select(currentValue)
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        Accessible.name: qsTr("Connected Kindle")
    }

    Text {
        visible: !root.management && root.connected && !root.mounting && !root.mountError
            && (!root.hasModel || root.invalid)
        Layout.fillWidth: true
        text: root.invalid ? oxygen.selection.firmwareValid
            ? oxygen.selection.kindle4 ? oxygen.compatibilityDetail
                : qsTr("This model and firmware combination is not supported by Oxygen.")
            : qsTr("Check the full firmware version in your Kindle’s Device Info.")
            : qsTr("Oxygen needs to identify the model before it can check compatibility.")
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: root.invalid ? Theme.error : Theme.secondary
        wrapMode: Text.WordWrap; lineHeight: 1.4
    }

    ActionButton {
        visible: !root.management && !root.inProgress && oxygen.firmwareEntryAllowed && !oxygen.developerMode
        text: root.hasFirmware ? qsTr("Change firmware version") : qsTr("Choose firmware version")
        onClicked: oxygen.surface = App.Surface.Details
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    visible: root.inProgress || root.selectedCount > 0
                    Layout.fillWidth: true
                    text: root.inProgress ? qsTr("Your setup is in progress")
                        : root.selectedCount === 1 ? qsTr("1 app selected") : qsTr("%1 apps selected").arg(root.selectedCount)
                    font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.bodySize
                    color: Theme.ink; wrapMode: Text.WordWrap
                }
                Text {
                    visible: root.inProgress
                    Layout.fillWidth: true
                    text: qsTr("Continue from where you left off.")
                    font.family: Theme.body; font.pixelSize: Theme.captionSize
                    color: Theme.secondary; wrapMode: Text.WordWrap; lineHeight: 1.35
                }
            }
            ActionButton {
                objectName: "installAppsButton"
                text: root.inProgress ? qsTr("Resume setup")
                    : root.management ? qsTr("Install selected") : qsTr("Set up and install")
                primary: true
                enabled: root.inProgress || (root.management ? oxygen.operation.canInstallApps : oxygen.operation.canStart)
                onClicked: root.management ? oxygen.operation.installSelectedApps() : oxygen.startUnlock()
            }
        }
        RowLayout {
            visible: !!root.managementError || !!oxygen.jobs.agent.summary
                || (!root.inProgress && !!root.downloads.summary)
            Layout.fillWidth: true
            spacing: 12
            ActivityIndicator {
                visible: root.managementBusy || !!root.downloads.busy
                running: visible
                implicitWidth: 20; implicitHeight: 20
            }
            Text {
                Layout.fillWidth: true
                text: root.managementError || root.downloads.error
                    || (root.managementBusy ? oxygen.jobs.agent.summary : root.downloads.summary)
                    || oxygen.jobs.agent.summary || ""
                font.family: Theme.body; font.pixelSize: Theme.captionSize
                color: root.managementError || root.downloads.error ? Theme.error : Theme.secondary
                wrapMode: Text.WordWrap; lineHeight: 1.35
            }
            ActionButton {
                visible: oxygen.operation.management.canRetry
                enabled: !root.managementBusy && !root.downloads.busy
                text: qsTr("Try again")
                onClicked: oxygen.operation.retryManagement()
            }
        }
    }

    GridLayout {
        id: appGrid
        Layout.fillWidth: true
        columns: width >= 820 ? 3 : width >= 500 ? 2 : 1
        columnSpacing: 16; rowSpacing: 16
        uniformCellWidths: true
        uniformCellHeights: true
        Repeater {
            // The catalogue order is fixed. Keep delegates alive across status updates.
            model: root.apps.length
            delegate: AbstractButton {
                id: tile
                required property int index
                readonly property var modelData: root.apps[index]
                readonly property bool installed: !!modelData.installed
                readonly property bool selected: modelData.selected
                readonly property bool available: !!modelData.available
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                implicitHeight: Math.max(226, tileContent.implicitHeight + 40)
                padding: 20
                hoverEnabled: true
                visible: available || installed
                enabled: !root.inProgress && !root.managementBusy
                focusPolicy: installed ? Qt.NoFocus : Qt.StrongFocus
                Accessible.role: installed ? Accessible.Grouping : Accessible.CheckBox
                Accessible.name: modelData.name
                Accessible.description: modelData.description + (installed ? ". " + qsTr("Installed") : available ? "" : ". " + modelData.reason)
                Accessible.checkable: !installed
                Accessible.checked: selected || installed
                onClicked: if (!installed && available) oxygen.operation.setToolSelected(modelData.id, !modelData.selected)
                background: Rectangle {
                    radius: 12
                    color: tile.down ? "#eaece6" : tile.selected ? "#f1f3ed" : tile.hovered && tile.enabled ? "#f7f7f4" : Theme.paper
                    border.width: tile.visualFocus || tile.selected ? 2 : 1
                    border.color: tile.visualFocus || tile.selected ? Theme.ink : Theme.border
                    Behavior on color { ColorAnimation { duration: 100 } }
                }
                contentItem: ColumnLayout {
                    id: tileContent
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Rectangle {
                            implicitWidth: 44; implicitHeight: 44
                            radius: 10
                            color: tile.selected ? "#dfe5d4" : "#f0f0ec"
                            Text {
                                anchors.centerIn: parent
                                text: tile.modelData.glyph || tile.modelData.name.substring(0, 1)
                                font.family: Theme.display; font.styleName: "Medium"; font.pixelSize: 21
                                color: tile.available || tile.installed ? Theme.ink : Theme.secondary
                            }
                        }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            implicitWidth: 22; implicitHeight: 22
                            radius: 11
                            color: tile.selected ? Theme.ink : "transparent"
                            border.width: tile.installed ? 0 : 1
                            border.color: tile.available ? "#aaa9a3" : "#ddddd8"
                            Text {
                                anchors.centerIn: parent
                                text: tile.selected || tile.installed ? "✓" : ""
                                font.family: Theme.body; font.pixelSize: 14
                                color: tile.selected ? Theme.paper : Theme.secondary
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: tile.modelData.name
                        font.family: Theme.display; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize
                        color: tile.available || tile.installed ? Theme.ink : Theme.secondary
                        wrapMode: Text.WordWrap
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        text: tile.modelData.description
                        font.family: Theme.body; font.pixelSize: Theme.captionSize
                        color: Theme.secondary
                        wrapMode: Text.WordWrap; lineHeight: 1.35
                    }
                    ActionButton {
                        visible: tile.installed && root.management
                        enabled: !!oxygen.jobs.agent.connected && !root.managementBusy
                        text: qsTr("Uninstall")
                        Accessible.name: qsTr("Uninstall %1").arg(tile.modelData.name)
                        onClicked: {
                            uninstallDialog.app = tile.modelData;
                            uninstallDialog.open();
                        }
                    }
                    Text {
                        visible: !tile.installed || !root.management
                        Layout.fillWidth: true
                        text: tile.installed ? qsTr("Installed")
                            : !tile.available ? tile.modelData.reason
                            : tile.selected ? qsTr("Selected") : tile.modelData.category || qsTr("Available to install")
                        font.family: Theme.body; font.pixelSize: 12
                        color: tile.selected ? Theme.ink : Theme.secondary
                        wrapMode: Text.WordWrap; lineHeight: 1.25
                    }
                }
            }
        }
    }

    Dialog {
        id: uninstallDialog
        parent: Overlay.overlay
        property var app: ({})
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 48)
        modal: true
        padding: 20
        background: Rectangle { color: Theme.paper; radius: 12; border.color: Theme.border }
        header: Label {
            text: uninstallDialog.title
            padding: 20; bottomPadding: 4
            font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize
            color: Theme.ink; wrapMode: Text.WordWrap
        }
        title: qsTr("Uninstall %1?").arg(app.name || "")
        standardButtons: Dialog.Cancel | Dialog.Ok
        onOpened: standardButton(Dialog.Ok).text = qsTr("Uninstall")
        onAccepted: oxygen.operation.uninstallApp(app.id)
        contentItem: Text {
            text: uninstallDialog.app.keepsReaderFiles
                ? qsTr("KOReader will be removed from your library. Its folder is kept in koreader-backup on your Kindle, including settings and reading history.")
                : qsTr("The app will be removed from your Kindle.")
            wrapMode: Text.WordWrap
            font.family: Theme.body; font.pixelSize: Theme.bodySize; color: Theme.secondary
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        ActionButton {
            visible: !root.inProgress
            text: qsTr("Manage storage")
            quiet: true
            onClicked: {
                oxygen.devices.refresh(true);
                oxygen.surface = App.Surface.Filler;
            }
        }
        ActionButton {
            visible: !root.management && !root.inProgress && !root.anyConnected && !oxygen.developerMode
            text: qsTr("Check compatibility")
            quiet: true
            onClicked: oxygen.surface = App.Surface.Details
        }
        Item { Layout.fillWidth: true }
    }
}
