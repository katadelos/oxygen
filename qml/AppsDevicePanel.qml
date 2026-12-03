pragma Translator: "HomePage"
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

Dialog {
    id: root
    required property var selectedNames
    readonly property int selectedCount: selectedNames.length
    readonly property bool hasDeviceData: oxygen.catalogs.available
    readonly property var downloads: oxygen.jobs.downloads
    readonly property bool anyConnected: oxygen.devices.devices.length > 0
    readonly property bool connected: oxygen.deviceConnected
    readonly property bool hasModel: (connected || !!oxygen.retainedDevice) && !!oxygen.selection.modelIdentified
    readonly property bool hasFirmware: (connected || !!oxygen.retainedDevice) && !!oxygen.selection.firmware
    readonly property bool management: !!oxygen.jobs.agent.setupComplete && !oxygen.operation.status.running
    readonly property bool inProgress: oxygen.operation.status.running
    readonly property bool managementBusy: !oxygen.operation.canSelectApps && !inProgress
    readonly property bool choosingFirmware: !management && !inProgress && oxygen.firmwareEntryAllowed
        && !mounting && !mountError
    readonly property bool enterMtpFirmware: !oxygen.settingsLocked && oxygen.devices.mtpFirmwareEntryAllowed
        && !mounting && !mountError
    readonly property bool setupUnavailable: hasDeviceData && !oxygen.settingsLocked && oxygen.setupUnavailableForModel
    readonly property bool invalid: hasDeviceData && !management && connected && hasFirmware
        && (!oxygen.selection.firmwareValid || (hasModel && (!oxygen.selection.compatible || !oxygen.selection.nativeSetup)))
    readonly property bool mounting: !!oxygen.devices.current.mounting
    readonly property bool waitingForStorage: oxygen.devices.identityPending && !oxygen.jobs.agent.connected
    readonly property string mountError: oxygen.devices.current.mountError || ""
    readonly property string managementError: oxygen.operation.management.error || oxygen.jobs.agent.error || ""

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(690, parent.width - 48)
    height: Math.min(parent.height - 64, panel.implicitHeight + topPadding + bottomPadding)
    padding: 24
    modal: true; focus: true; popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    header: null; footer: null
    Overlay.modal: Rectangle { color: Qt.alpha(Theme.ink, 0.28) }
    background: Rectangle { radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border }
    contentItem: ScrollView {
        id: scroller
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            id: panel
            width: scroller.availableWidth
            spacing: 16
            RowLayout {
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: root.selectedCount ? qsTr("Review selection")
                        : root.management ? qsTr("Manage apps") : qsTr("Device setup")
                    font.family: Theme.display; font.pixelSize: Theme.titleSize; font.weight: Font.DemiBold
                    color: Theme.ink; wrapMode: Text.Wrap; Accessible.role: Accessible.Heading
                }
                ActionButton {
                    text: qsTr("Close"); quiet: true
                    onClicked: root.close()
                }
            }
            RowLayout {
                visible: !root.hasDeviceData
                Layout.fillWidth: true
                spacing: 8
                ActivityIndicator {
                    visible: oxygen.catalogs.loading; running: visible
                    implicitWidth: 18; implicitHeight: 18
                }
                Text {
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    text: oxygen.catalogs.error || qsTr("Loading device details…")
                    textFormat: Text.PlainText; wrapMode: Text.Wrap
                    color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
                }
                ActionButton {
                    visible: !!oxygen.catalogs.error && !oxygen.catalogs.loading
                    text: qsTr("Try again"); onClicked: oxygen.catalogs.refresh()
                }
            }
            Rectangle {
                id: deviceCard
                readonly property real summaryWidth: width - 2 * Theme.panelInset - readerIcon.implicitWidth
                    - deviceInfo.columnSpacing - (installActions.visible ? deviceInfo.columnSpacing + installActions.implicitWidth : 0)
                readonly property bool compact: summaryWidth < Math.max(root.enterMtpFirmware ? 320 : 200,
                    root.choosingFirmware ? firmwareField.singleLineWidth : 0)
                Layout.fillWidth: true
                implicitHeight: Math.max(110, deviceInfo.implicitHeight + 36)
                radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border

                GridLayout {
                    id: deviceInfo
                    anchors.fill: parent
                    anchors.leftMargin: Theme.panelInset; anchors.rightMargin: Theme.panelInset
                    anchors.topMargin: 18; anchors.bottomMargin: 18
                    columns: deviceCard.compact ? 2 : 3
                    columnSpacing: 18; rowSpacing: 12
                    KindleIcon {
                        id: readerIcon
                        Layout.row: 0; Layout.column: 0
                        Layout.alignment: Qt.AlignVCenter
                        classic: root.hasModel && oxygen.selection.kindle4
                    }
                    ColumnLayout {
                        Layout.row: 0; Layout.column: 1
                        Layout.fillWidth: true; Layout.minimumWidth: 0
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            text: root.hasModel ? oxygen.selection.deviceName
                                : root.connected ? qsTr("Your Kindle")
                                : root.anyConnected ? qsTr("Choose your Kindle") : qsTr("Connect your Kindle")
                            textFormat: Text.PlainText
                            font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: Theme.sectionSize
                            color: Theme.ink; wrapMode: Text.Wrap
                            Accessible.role: Accessible.Heading
                        }
                        Flow {
                            id: firmwareField
                            readonly property real singleLineWidth: firmwareLabel.implicitWidth + spacing + cardFirmwarePicker.implicitWidth
                                + (root.hasFirmware ? 0 : spacing + requiredLabel.implicitWidth)
                            visible: root.choosingFirmware
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            spacing: 9
                            Text {
                                id: firmwareLabel
                                height: cardFirmwarePicker.height
                                text: qsTranslate("DevicePage", "Firmware")
                                font.family: Theme.body; font.pixelSize: Theme.captionSize
                                color: Theme.secondary; verticalAlignment: Text.AlignVCenter
                            }
                            Kindle4FirmwarePicker {
                                id: cardFirmwarePicker
                                implicitWidth: Math.max(90, contentItem.implicitWidth + leftPadding + rightPadding)
                                width: Math.min(firmwareField.width, implicitWidth)
                                height: 34
                                leftPadding: 11; rightPadding: 31
                                displayText: currentIndex < 0 ? qsTr("Choose version") : currentText
                                Accessible.description: root.hasFirmware ? "" : qsTr("Required") + ". " + oxygen.compatibilityDetail
                            }
                            Text {
                                id: requiredLabel
                                visible: !root.hasFirmware
                                height: cardFirmwarePicker.height
                                text: qsTr("Required")
                                font.family: Theme.body; font.pixelSize: Theme.captionSize; font.weight: Font.Medium
                                color: Theme.error; verticalAlignment: Text.AlignVCenter
                            }
                        }
                        MtpFirmwareEditor {
                            visible: root.enterMtpFirmware
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                        }
                        Text {
                            visible: text.length > 0
                            Layout.fillWidth: true
                            text: {
                                if (root.mountError) return root.mountError;
                                if (root.waitingForStorage && oxygen.retainedDevice) return qsTranslate("AppView", "Waiting for your Kindle’s storage…");
                                if (root.mounting) return oxygen.devices.current.mountMessage;
                                if (root.management && !oxygen.jobs.agent.connected)
                                    return qsTr("Open Oxygen in your Kindle library, then connect its USB cable to manage apps.");
                                if (!root.connected) return root.anyConnected ? qsTr("Choose the connected device you want to set up.")
                                    : qsTr("Use a USB data cable. Your device will appear here automatically.");
                                if (!root.hasDeviceData) return "";
                                if (root.setupUnavailable) return oxygen.compatibilityDetail;
                                if (root.enterMtpFirmware) return "";
                                if (root.choosingFirmware) return root.hasFirmware ? "" : oxygen.compatibilityDetail;
                                if (root.hasFirmware) return qsTr("Firmware %1").arg(oxygen.selection.firmware);
                                if (root.management) return "";
                                if (oxygen.devices.current.storageReady) return oxygen.compatibilityDetail;
                                return qsTr("Waiting for firmware. Make your Kindle’s storage available over USB.");
                            }
                            textFormat: Text.PlainText
                            font.family: Theme.body; font.pixelSize: Theme.labelSize
                            color: root.mountError ? Theme.error : Theme.secondary
                            wrapMode: Text.WordWrap; lineHeight: 1.12
                        }
                        ActionButton {
                            visible: !!root.mountError
                            text: qsTr("Try again"); quiet: true
                            onClicked: oxygen.devices.refresh(true)
                        }
                    }
                    ColumnLayout {
                        id: installActions
                        visible: !root.setupUnavailable
                        Layout.row: deviceCard.compact ? 1 : 0; Layout.column: deviceCard.compact ? 1 : 2
                        Layout.alignment: deviceCard.compact ? Qt.AlignLeft : Qt.AlignRight
                        spacing: 7
                        RowLayout {
                            spacing: 8
                            ActivityIndicator {
                                visible: root.mounting || root.waitingForStorage
                                running: visible
                                implicitWidth: 18; implicitHeight: 18
                            }
                            ActionButton {
                                id: installButton
                                objectName: "installAppsButton"
                                text: root.inProgress ? qsTr("Resume setup")
                                    : root.management ? qsTr("Install selected") : qsTr("Set up and install")
                                primary: true
                                Accessible.description: root.inProgress ? qsTr("Continue from where you left off.") : selectionCount.text
                                enabled: root.inProgress || (root.management ? oxygen.operation.canInstallApps
                                    : oxygen.operation.canStart && (!oxygen.selection.kindle4
                                        || oxygen.devices.current.model === oxygen.selection.modelId))
                                onClicked: {
                                    if (root.management)
                                        oxygen.operation.installSelectedApps();
                                    else if (oxygen.startUnlock())
                                        root.close();
                                }
                            }
                        }
                        Text {
                            id: selectionCount
                            visible: !root.inProgress
                            Layout.alignment: Qt.AlignHCenter
                            Layout.minimumHeight: countMetrics.height
                            text: root.selectedCount === 1 ? qsTr("1 app selected")
                                : root.selectedCount > 1 ? qsTr("%1 apps selected").arg(root.selectedCount) : ""
                            font.family: Theme.body; font.pixelSize: Theme.captionSize; color: Theme.secondary
                            Accessible.ignored: !root.selectedCount
                            FontMetrics { id: countMetrics; font: selectionCount.font }
                        }
                    }
                }
            }

            FormPicker {
                visible: oxygen.devices.devices.length > 1
                enabled: !root.managementBusy && !oxygen.jobs.agent.connected
                Layout.fillWidth: true
                implicitHeight: Theme.controlHeight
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
                font.family: Theme.body; font.pixelSize: Theme.bodySize
                Accessible.name: qsTr("Connected Kindle")
            }

            Text {
                visible: root.hasDeviceData && !root.management && !root.setupUnavailable && root.connected && !root.mounting && !root.mountError
                    && (!root.hasModel || root.invalid)
                Layout.fillWidth: true
                text: root.invalid ? oxygen.selection.firmwareValid
                    ? oxygen.selection.kindle4 ? oxygen.compatibilityDetail
                        : qsTr("This model and firmware combination is not supported by Oxygen.")
                    : qsTr("Check the full firmware version in your Kindle’s Device Info.")
                    : qsTr("Oxygen needs to identify the model before it can check compatibility.")
                font.family: Theme.body; font.pixelSize: Theme.bodySize
                color: root.invalid ? Theme.error : Theme.secondary
                wrapMode: Text.WordWrap; lineHeight: 1.16
            }

            RowLayout {
                visible: !!root.managementError || !!root.downloads.error || !!oxygen.jobs.agent.summary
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
                    textFormat: Text.PlainText
                    font.family: Theme.body; font.pixelSize: Theme.captionSize
                    color: root.managementError || root.downloads.error ? Theme.error : Theme.secondary
                    wrapMode: Text.WordWrap; lineHeight: 1.16
                }
                ActionButton {
                    visible: oxygen.operation.management.canRetry
                    enabled: !root.managementBusy && !root.downloads.busy
                    text: qsTr("Try again")
                    onClicked: oxygen.operation.retryManagement()
                }
            }
            Text {
                Layout.fillWidth: true
                visible: root.selectedNames.length > 0
                text: root.selectedNames.join(", ")
                textFormat: Text.PlainText; wrapMode: Text.Wrap
                font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary
                Accessible.name: qsTr("Selected apps") + ". " + text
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
    }
}
