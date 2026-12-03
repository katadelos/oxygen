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
    readonly property bool choosingFirmware: !management && !inProgress && oxygen.firmwareEntryAllowed
        && !mounting && !mountError
    readonly property bool enterMtpFirmware: !oxygen.settingsLocked && oxygen.devices.mtpFirmwareEntryAllowed
        && !mounting && !mountError
    readonly property bool setupUnavailable: !oxygen.settingsLocked && oxygen.setupUnavailableForModel
    readonly property bool invalid: !management && connected && hasFirmware
        && (!oxygen.selection.firmwareValid || (hasModel && (!oxygen.selection.compatible || !oxygen.selection.nativeSetup)))
    readonly property bool mounting: !!oxygen.devices.current.mounting
    readonly property bool waitingForStorage: oxygen.devices.identityPending && !oxygen.jobs.agent.connected
    readonly property string mountError: oxygen.devices.current.mountError || ""
    readonly property string managementError: oxygen.operation.management.error || oxygen.jobs.agent.error || ""
    readonly property var apps: oxygen.selection.tools
    readonly property var visibleApps: apps.filter(app => app.available || app.installed)
    readonly property int selectedCount: oxygen.selection.selectedTools.length
    showBack: false
    title: qsTranslate("Sidebar", "Apps")
    maxContentWidth: Theme.workspaceWidth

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
                        if (root.setupUnavailable) return oxygen.compatibilityDetail;
                        if (root.enterMtpFirmware) return "";
                        if (root.choosingFirmware) return root.hasFirmware ? "" : oxygen.compatibilityDetail;
                        if (root.hasFirmware) return qsTr("Firmware %1").arg(oxygen.selection.firmware);
                        if (root.management) return "";
                        if (oxygen.devices.current.storageReady) return oxygen.compatibilityDetail;
                        return qsTr("Waiting for firmware. Make your Kindle’s storage available over USB.");
                    }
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
                        onClicked: root.management ? oxygen.operation.installSelectedApps() : oxygen.startUnlock()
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
        visible: !root.management && !root.setupUnavailable && root.connected && !root.mounting && !root.mountError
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

    Pane {
        id: catalog
        visible: root.visibleApps.length > 0
        Layout.fillWidth: true
        padding: 1
        background: Rectangle {
            radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border
        }
        contentItem: ColumnLayout {
            spacing: 0
            Repeater {
                // Keeping the delegates alive preserves keyboard focus when a selection changes.
                model: root.visibleApps.length
                delegate: CheckDelegate {
                    id: appRow
                    required property int index
                    readonly property var app: root.visibleApps[index]
                    readonly property bool installed: !!app.installed
                    Layout.fillWidth: true
                    implicitHeight: Math.max(68, rowContents.implicitHeight + topPadding + bottomPadding)
                    horizontalPadding: Theme.panelInset; verticalPadding: 10
                    enabled: !root.inProgress && !root.managementBusy
                    checkable: !installed
                    checked: oxygen.selection.selectedTools.includes(app.id)
                    indicator: null
                    focusPolicy: installed ? Qt.NoFocus : Qt.StrongFocus
                    hoverEnabled: !installed
                    Accessible.role: installed ? Accessible.Grouping : Accessible.CheckBox
                    Accessible.name: app.name
                    Accessible.description: installed ? qsTr("Installed") + ". " + app.description : app.description
                    Accessible.checkable: checkable; Accessible.checked: checked
                    onToggled: oxygen.operation.setToolSelected(app.id, checked)
                    Keys.onReturnPressed: if (checkable && enabled) click()
                    background: Rectangle {
                        topLeftRadius: appRow.index === 0 ? Theme.panelRadius - catalog.padding : 0
                        topRightRadius: topLeftRadius
                        bottomLeftRadius: appRow.index === root.visibleApps.length - 1 ? Theme.panelRadius - catalog.padding : 0
                        bottomRightRadius: bottomLeftRadius
                        color: appRow.down && !appRow.installed ? Theme.pressed : appRow.checked ? Theme.tint
                            : appRow.hovered && appRow.enabled ? Theme.control : Theme.paper
                        Rectangle {
                            visible: appRow.index > 0
                            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
                            height: 1; color: Theme.divider
                        }
                        Rectangle {
                            visible: appRow.visualFocus
                            anchors.fill: parent; anchors.margins: 2
                            radius: 6; color: "transparent"; border.width: 2; border.color: Theme.accent
                        }
                    }
                    contentItem: RowLayout {
                        id: rowContents
                        spacing: 17
                        AppIcon {
                            appId: appRow.app.id
                            stroke: appRow.checked ? Theme.accent : Theme.secondary
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; Layout.minimumWidth: 0
                            spacing: Theme.textGap
                            Text {
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                                text: appRow.app.name; textFormat: Text.PlainText
                                font.family: Theme.body; font.weight: Font.DemiBold; font.pixelSize: Theme.keySize
                                color: Theme.ink; wrapMode: Text.Wrap
                            }
                            Text {
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                                text: appRow.app.description; textFormat: Text.PlainText
                                font.family: Theme.body; font.pixelSize: Theme.labelSize
                                color: Theme.secondary; wrapMode: Text.Wrap; lineHeight: 1.14
                            }
                        }
                        Rectangle {
                            visible: !appRow.installed
                            implicitWidth: 18; implicitHeight: 18; radius: 4
                            color: appRow.checked ? Theme.accent : Theme.paper
                            border.color: appRow.checked ? Theme.accent : Theme.controlBorder
                            Accessible.ignored: true
                            Canvas {
                                anchors.centerIn: parent
                                width: 12; height: 10; visible: appRow.checked
                                onPaint: {
                                    const ctx = getContext("2d");
                                    ctx.clearRect(0, 0, width, height);
                                    ctx.strokeStyle = Theme.paper; ctx.lineWidth = 1.7;
                                    ctx.lineCap = "round"; ctx.lineJoin = "round";
                                    ctx.beginPath(); ctx.moveTo(1, 5); ctx.lineTo(4.5, 8.5);
                                    ctx.lineTo(11, 1.3); ctx.stroke();
                                }
                            }
                        }
                        GridLayout {
                            visible: appRow.installed
                            columns: catalog.width < 630 ? 1 : 2
                            columnSpacing: 10; rowSpacing: 5
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: qsTr("Installed")
                                font.family: Theme.body; font.pixelSize: Theme.captionSize; font.weight: Font.Medium
                                color: Theme.secondary
                            }
                            ActionButton {
                                id: uninstallButton
                                visible: root.management && appRow.app.removable
                                enabled: !!oxygen.jobs.agent.connected && !root.managementBusy
                                text: qsTr("Uninstall")
                                implicitHeight: 32; horizontalPadding: 11
                                font.pixelSize: Theme.captionSize
                                Accessible.name: qsTr("Uninstall %1").arg(appRow.app.name)
                                onClicked: {
                                    uninstallDialog.app = appRow.app;
                                    uninstallDialog.session = oxygen.jobs.agent.session;
                                    uninstallDialog.openFrom(uninstallButton);
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    ConfirmDialog {
        id: uninstallDialog
        property var app: ({})
        property string session
        title: qsTr("Uninstall %1?").arg(app.name || "")
        message: app.keepsReaderFiles
            ? qsTr("KOReader will be removed from your library. Its folder is kept in koreader-backup on your Kindle, including settings and reading history.")
            : qsTr("The app will be removed from your Kindle.")
        confirmText: qsTr("Uninstall")
        confirmEnabled: root.management && !root.managementBusy && !!oxygen.jobs.agent.connected
            && oxygen.jobs.agent.session === session && root.apps.some(item => item.id === app.id && item.installed && item.removable)
        onAccepted: oxygen.operation.uninstallApp(app.id)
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
