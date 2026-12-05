pragma ComponentBehavior: Bound
pragma Translator: "HomePage"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

Dialog {
    id: root
    required property var selectedIds
    signal browseRequested()

    readonly property bool connected: oxygen.deviceConnected
    readonly property bool anyConnected: oxygen.devices.devices.length > 0
    readonly property bool hasModel: (connected || !!oxygen.retainedDevice) && oxygen.selection.modelIdentified
    readonly property bool hasFirmware: (connected || !!oxygen.retainedDevice) && !!oxygen.selection.firmware
    readonly property bool inProgress: oxygen.operation.status.running
    readonly property bool management: oxygen.jobs.agent.setupComplete && !inProgress
    readonly property bool managementBusy: !oxygen.operation.canSelectApps && !inProgress
    readonly property bool mounting: !!oxygen.devices.current.mounting
    readonly property bool waitingForStorage: oxygen.devices.identityPending && !oxygen.jobs.agent.connected
    readonly property string mountError: oxygen.devices.current.mountError || ""
    readonly property bool choosingFirmware: !management && !inProgress && oxygen.firmwareEntryAllowed && !mounting && !mountError
    readonly property bool enterMtpFirmware: !oxygen.settingsLocked && oxygen.devices.mtpFirmwareEntryAllowed && !mounting && !mountError
    readonly property bool setupUnavailable: oxygen.catalogs.available && !oxygen.settingsLocked && oxygen.setupUnavailableForModel
    readonly property bool invalid: oxygen.catalogs.available && !management && connected && hasFirmware
        && (!oxygen.selection.firmwareValid || (hasModel && (!oxygen.selection.compatible || !oxygen.selection.nativeSetup)))
    readonly property var downloads: oxygen.jobs.downloads
    readonly property string activity: oxygen.operation.management.activity
    readonly property string operationError: oxygen.operation.management.error
        || (activity ? "" : oxygen.jobs.agent.error || downloads.error || "")

    readonly property var chosenApps: selectedIds.size ? oxygen.selection.tools.filter(app => selectedIds.has(app.id)) : []
    property var submission: null
    readonly property bool currentSubmission: !!submission && management && submission.session === oxygen.jobs.agent.session
        && (oxygen.jobs.agent.connected || managementBusy || oxygen.operation.management.canRetry)
    readonly property var reviewApps: currentSubmission ? submission.apps : chosenApps
    readonly property bool retryInstall: currentSubmission && oxygen.operation.management.canRetry
    readonly property bool installDone: currentSubmission && !managementBusy && !retryInstall && !operationError && oxygen.jobs.agent.inventoryKnown
        && submission.apps.every(app => oxygen.jobs.agent.installedApps.includes(app.id))
    readonly property bool chooseApps: !reviewApps.length && !inProgress && !managementBusy

    readonly property string deviceMessage: {
        if (mountError) return mountError;
        if (waitingForStorage && oxygen.retainedDevice) return qsTranslate("AppView", "Waiting for your Kindle’s storage…");
        if (mounting) return oxygen.devices.current.mountMessage;
        if (management && !oxygen.jobs.agent.connected)
            return qsTr("Open Oxygen in your Kindle library, then connect its USB cable to manage apps.");
        if (!connected) return anyConnected ? qsTr("Choose the connected device you want to set up.")
                                            : qsTr("Use a USB data cable. Your device will appear here automatically.");
        if (management || !oxygen.catalogs.available) return "";
        if (setupUnavailable) return oxygen.compatibilityDetail;
        if (!hasModel) return qsTr("Oxygen needs to identify the model before it can check compatibility.");
        if (invalid) {
            if (!oxygen.selection.firmwareValid) return qsTr("Check the full firmware version in your Kindle’s Device Info.");
            return oxygen.selection.kindle4 ? oxygen.compatibilityDetail
                : qsTr("This model and firmware combination is not supported by Oxygen.");
        }
        if (enterMtpFirmware || hasFirmware) return "";
        if (choosingFirmware || oxygen.devices.current.storageReady) return oxygen.compatibilityDetail;
        return qsTr("Waiting for firmware. Make your Kindle’s storage available over USB.");
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(540, parent.width - 40)
    height: Math.min(parent.height - 48, panel.implicitHeight + topPadding + bottomPadding)
    padding: 24
    modal: true; focus: true; popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    title: inProgress ? qsTr("Resume setup") : management ? qsTr("Install apps") : qsTr("Device setup")
    header: null; footer: null
    Overlay.modal: Rectangle { color: Qt.alpha(Theme.ink, 0.28) }
    background: Rectangle { radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border }

    component PanelText: Text {
        Layout.fillWidth: true; Layout.minimumWidth: 0
        font.family: Theme.body; font.pixelSize: Theme.labelSize
        textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Theme.secondary
    }

    contentItem: ColumnLayout {
        id: panel
        spacing: 16

        PanelText {
            text: root.title
            font.family: Theme.display; font.pixelSize: Theme.titleSize; font.weight: Font.DemiBold
            color: Theme.ink; Accessible.role: Accessible.Heading
        }

        ListView {
            id: review
            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 0
            Layout.preferredHeight: (headerItem ? headerItem.height : 0) + count * 38
            model: root.reviewApps
            clip: true; boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height
            activeFocusOnTab: interactive
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            header: ColumnLayout {
                width: review.width
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true; spacing: 12
                    KindleIcon {
                        Layout.preferredWidth: 28; Layout.preferredHeight: 40
                        classic: root.hasModel && oxygen.selection.kindle4
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; spacing: 3
                        PanelText {
                            text: root.hasModel ? oxygen.selection.deviceName : root.connected ? qsTr("Your Kindle")
                                : root.anyConnected ? qsTr("Choose your Kindle") : qsTr("Connect your Kindle")
                            font.pixelSize: Theme.keySize; font.weight: Font.DemiBold; color: Theme.ink
                        }
                        PanelText {
                            visible: root.hasFirmware && !root.choosingFirmware && !root.enterMtpFirmware
                            text: qsTr("Firmware %1").arg(oxygen.selection.firmware)
                            font.pixelSize: Theme.captionSize
                        }
                    }
                    ActionButton {
                        visible: !root.inProgress
                        text: qsTr("Manage storage"); quiet: true; font.pixelSize: Theme.captionSize
                        onClicked: {
                            root.close();
                            oxygen.devices.refresh(true);
                            oxygen.surface = App.Surface.Filler;
                        }
                    }
                }

                FormPicker {
                    visible: oxygen.devices.devices.length > 1
                    enabled: !root.managementBusy && !oxygen.jobs.agent.connected
                    Layout.fillWidth: true
                    model: {
                        if (!visible) return [];
                        const models = oxygen.selection.devices;
                        return oxygen.devices.devices.map(device => {
                            const known = device.modelId && models.find(entry => entry.id === device.modelId);
                            return {id: device.id, label: known?.label || device.name || qsTr("Kindle")};
                        });
                    }
                    textRole: "label"; valueRole: "id"
                    currentValue: oxygen.devices.current.id
                    displayText: currentIndex < 0 ? qsTr("Choose a connected Kindle") : currentText
                    onActivated: oxygen.devices.select(currentValue)
                    Accessible.name: qsTr("Connected Kindle")
                }

                RowLayout {
                    visible: root.choosingFirmware
                    spacing: 10
                    PanelText { text: qsTranslate("DevicePage", "Firmware"); Layout.fillWidth: false }
                    Kindle4FirmwarePicker {
                        implicitWidth: Math.max(90, contentItem.implicitWidth + leftPadding + rightPadding)
                        implicitHeight: 34; leftPadding: 11; rightPadding: 31
                        displayText: currentIndex < 0 ? qsTr("Choose version") : currentText
                        Accessible.description: root.hasFirmware ? "" : qsTr("Required") + ". " + oxygen.compatibilityDetail
                    }
                    PanelText { visible: !root.hasFirmware; text: qsTr("Required"); color: Theme.error }
                }
                MtpFirmwareEditor {
                    visible: root.enterMtpFirmware
                    Layout.fillWidth: true
                }

                RowLayout {
                    visible: !oxygen.catalogs.available
                    Layout.fillWidth: true; spacing: 8
                    ActivityIndicator {
                        visible: oxygen.catalogs.loading; running: visible
                        implicitWidth: 18; implicitHeight: 18
                    }
                    PanelText { text: oxygen.catalogs.error || qsTr("Loading device details…") }
                    ActionButton {
                        visible: !!oxygen.catalogs.error && !oxygen.catalogs.loading
                        text: qsTr("Try again"); quiet: true; onClicked: oxygen.catalogs.refresh()
                    }
                }
                RowLayout {
                    visible: !!deviceInfo.text
                    Layout.fillWidth: true; spacing: 8
                    ActivityIndicator {
                        visible: root.mounting || root.waitingForStorage; running: visible
                        implicitWidth: 18; implicitHeight: 18
                    }
                    PanelText {
                        id: deviceInfo
                        text: root.deviceMessage
                        color: root.mountError || root.invalid ? Theme.error : Theme.secondary
                    }
                    ActionButton {
                        visible: !!root.mountError
                        text: qsTr("Try again"); quiet: true; onClicked: oxygen.devices.refresh(true)
                    }
                }
                ActionButton {
                    visible: !root.management && !root.inProgress && !root.anyConnected && !oxygen.developerMode
                    text: qsTr("Check compatibility"); quiet: true
                    onClicked: {
                        root.close();
                        oxygen.surface = App.Surface.Details;
                    }
                }

                Rectangle {
                    Layout.fillWidth: true; Layout.topMargin: 6; Layout.bottomMargin: 3
                    implicitHeight: 1; color: Theme.divider
                }
                PanelText {
                    visible: root.reviewApps.length > 0
                    text: root.installDone ? qsTranslate("AgentClient", "Your selected apps are installed.")
                        : root.reviewApps.length === 1 ? qsTr("1 app selected") : qsTr("%1 apps selected").arg(root.reviewApps.length)
                    font.pixelSize: Theme.keySize; font.weight: Font.DemiBold; color: Theme.ink
                    Accessible.role: Accessible.Heading
                }
                PanelText {
                    visible: root.chooseApps
                    text: qsTr("Select apps in the catalogue, then return here to install them on your Kindle.")
                }
                RowLayout {
                    visible: !!progress.text || (oxygen.operation.management.canRetry && !root.retryInstall)
                    Layout.fillWidth: true; spacing: 8
                    ActivityIndicator {
                        visible: root.managementBusy || root.downloads.busy; running: visible
                        implicitWidth: 18; implicitHeight: 18
                    }
                    PanelText {
                        id: progress
                        text: root.operationError || (root.downloads.busy ? root.downloads.summary
                            : root.activity ? oxygen.jobs.progress.message || root.activity : "")
                        color: root.operationError ? Theme.error : Theme.secondary
                    }
                    ActionButton {
                        visible: oxygen.operation.management.canRetry && !root.retryInstall
                        enabled: !root.managementBusy && !root.downloads.busy
                        text: qsTr("Try again"); quiet: true; onClicked: oxygen.operation.retryManagement()
                    }
                }
            }

            delegate: RowLayout {
                id: reviewRow
                required property var modelData
                width: review.width - 12; height: 38
                spacing: 10
                AppTile { app: reviewRow.modelData; size: 24 }
                PanelText { text: reviewRow.modelData.name; color: Theme.ink; elide: Text.ElideRight; wrapMode: Text.NoWrap }
            }
        }

        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider }
        RowLayout {
            Layout.fillWidth: true; spacing: 8
            Item { Layout.fillWidth: true }
            ActionButton {
                visible: !root.installDone
                text: qsTr("Close"); quiet: true; onClicked: root.close()
            }
            ActionButton {
                objectName: "installAppsButton"; primary: true
                visible: !root.setupUnavailable || root.chooseApps || root.retryInstall
                text: root.installDone ? qsTranslate("WizardPage", "Done")
                    : root.retryInstall ? qsTr("Try again") : root.inProgress ? qsTr("Resume setup")
                    : root.chooseApps ? qsTr("Choose apps") : root.management ? qsTr("Install selected") : qsTr("Set up and install")
                enabled: root.installDone || root.inProgress || root.chooseApps
                    || (root.retryInstall ? !root.managementBusy && !root.downloads.busy
                        : root.management ? oxygen.operation.canInstallApps
                        : oxygen.operation.canStart && (!oxygen.selection.kindle4 || oxygen.devices.current.model === oxygen.selection.modelId))
                onClicked: {
                    if (root.installDone) {
                        root.close();
                    } else if (root.retryInstall) {
                        oxygen.operation.retryManagement();
                    } else if (root.chooseApps) {
                        root.browseRequested();
                        root.close();
                    } else if (root.management) {
                        const attempt = {session: oxygen.jobs.agent.session, apps: root.chosenApps};
                        if (oxygen.operation.installSelectedApps()) root.submission = attempt;
                    } else if (oxygen.startUnlock()) {
                        root.close();
                    }
                }
            }
        }
    }
}
