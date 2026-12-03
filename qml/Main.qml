import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: window
    visible: true
    width: 1100; height: 820
    minimumWidth: 800; minimumHeight: 680
    title: "Oxygen"
    color: Theme.canvas
    font.family: Theme.body; font.pixelSize: Theme.bodySize; font.weight: Font.Normal
    palette { window: Theme.canvas; windowText: Theme.ink; base: Theme.paper; text: Theme.ink; button: Theme.paper; buttonText: Theme.ink; highlight: Theme.accent; highlightedText: Theme.paper }
    readonly property bool connected: oxygen.devices.devices.length > 0 || !!oxygen.jobs.agent.connected
    readonly property string connectedLabel: {
        if (!connected) return qsTr("No Kindle connected");
        const full = oxygen.connectedDeviceName;
        if (!full) return oxygen.devices.devices.length > 1
            ? qsTranslate("HomePage", "Choose a connected Kindle") : qsTr("Kindle connected");
        const year = /\s+\(\d{4}(?:\/\d{4})?\)$/;
        const family = full.replace(year, "");
        const needsYear = oxygen.selection.devices.some(model =>
            model.label !== full && model.label.replace(year, "") === family);
        const name = (needsYear ? full : family).replace(/^Kindle (?=[A-Za-z])/, "");
        return qsTr("%1 connected").arg(name);
    }

    Sidebar {
        id: sidebar
        anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom
        width: window.width < 940 ? 196 : 208
    }
    Rectangle {
        id: toolbar
        anchors.left: sidebar.right; anchors.right: parent.right; anchors.top: parent.top
        height: Math.max(sidebar.mastheadHeight, pageTitle.implicitHeight + 12)
        color: Theme.paper
        readonly property bool compact: width < 640
        readonly property int gutter: pageLoader.page?.contentGutter ?? Theme.pageGutter
        readonly property bool hasBack: pageLoader.page?.showBack ?? false
        Rectangle {
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            height: 1; color: Theme.divider
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: toolbar.hasBack ? 4 : toolbar.gutter
            anchors.rightMargin: toolbar.gutter
            spacing: toolbar.compact ? 8 : 12
            ActionButton {
                visible: toolbar.hasBack
                implicitWidth: 32; implicitHeight: 34; horizontalPadding: 0
                text: "\u2190"; quiet: true; font.pixelSize: 20
                Accessible.name: pageLoader.page?.backLabel ?? ""
                ToolTip.visible: hovered
                ToolTip.text: Accessible.name
                onClicked: pageLoader.page.goBack()
            }
            Text {
                id: pageTitle
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: pageLoader.page?.title ?? ""
                color: Theme.ink; textFormat: Text.PlainText
                font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: toolbar.compact ? Theme.titleSize - 2 : Theme.titleSize
                font.letterSpacing: -0.45
                lineHeightMode: Text.FixedHeight; lineHeight: toolbar.compact ? 26 : 30
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            Loader {
                readonly property Item action: item as Item
                enabled: pageLoader.enabled
                sourceComponent: pageLoader.page?.headerAction ?? null
                visible: !!sourceComponent
                Layout.preferredWidth: action?.implicitWidth ?? 0
                Layout.preferredHeight: action?.implicitHeight ?? 0
            }
            Button {
                id: connectionButton
                objectName: "connectionButton"
                readonly property string detail: {
                    if (!enabled || oxygen.settingsLocked) return "";
                    if (oxygen.setupUnavailableForModel) return qsTr("Setup unavailable");
                    if (oxygen.devices.mtpFirmwareEntryAllowed) {
                        const entered = oxygen.devices.current.enteredFirmware;
                        return entered ? qsTranslate("WizardPage", "Firmware %1 (entered)").arg(entered)
                                       : qsTr("Enter firmware version");
                    }
                    return "";
                }
                visible: oxygen.preferences.languageChosen
                enabled: window.connected
                text: oxygen.developerMode ? qsTr("Preview · %1").arg(window.connectedLabel) : window.connectedLabel
                implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
                Layout.maximumWidth: toolbar.compact ? 205 : 320
                implicitHeight: Math.max(34, contentItem.implicitHeight + 8); horizontalPadding: 6; verticalPadding: 0
                hoverEnabled: true; focusPolicy: Qt.StrongFocus
                contentItem: RowLayout {
                    spacing: 7
                    Rectangle {
                        implicitWidth: 7; implicitHeight: 7; radius: width / 2
                        color: window.connected ? Theme.success : Qt.alpha(Theme.secondary, 0.6)
                    }
                    ColumnLayout {
                        Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 1
                        Text {
                            text: connectionButton.text
                            Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideRight
                            font.family: Theme.body; font.weight: Font.Medium; font.pixelSize: Theme.captionSize
                            color: window.connected ? Theme.success : Theme.secondary
                        }
                        Text {
                            visible: !!connectionButton.detail; text: connectionButton.detail
                            Layout.fillWidth: true; Layout.minimumWidth: 0; elide: Text.ElideRight
                            font.family: Theme.body; font.pixelSize: Theme.captionSize; color: Theme.secondary
                        }
                    }
                    Text {
                        visible: connectionButton.enabled
                        text: "›"; color: Theme.secondary
                        font.family: Theme.body; font.pixelSize: 16
                        Accessible.ignored: true
                    }
                }
                background: ControlBackground {
                    targetControl: connectionButton
                    radius: 6
                    hoverColor: Theme.tint; pressedColor: Theme.pressed
                }
                Accessible.name: [text, detail].filter(Boolean).join(". ")
                Accessible.description: enabled ? [qsTranslate("DevicePage", "About device"),
                    oxygen.connectedDeviceName, oxygen.connectionChannel].filter(Boolean).join(" · ") : ""
                ToolTip.visible: hovered && enabled
                ToolTip.text: Accessible.description
                ToolTip.delay: 300
                onClicked: oxygen.surface = App.Surface.Device
            }
        }
    }
    Loader {
        id: pageLoader
        readonly property SurfacePage page: item as SurfacePage
        readonly property url appsPage: Qt.resolvedUrl("HomePage.qml")
        readonly property url destination: Qt.resolvedUrl(oxygen.preferences.languageChosen ? oxygen.surfacePage : "LanguagePage.qml")
        anchors.left: sidebar.right; anchors.right: parent.right
        anchors.top: toolbar.bottom; anchors.bottom: parent.bottom
        source: destination
        enabled: source.toString() === destination.toString()
        Behavior on source {
            enabled: Theme.animate && !!pageLoader.page
                && (pageLoader.source.toString() === pageLoader.appsPage.toString()
                    || pageLoader.destination.toString() === pageLoader.appsPage.toString())
            SequentialAnimation {
                NumberAnimation { target: pageLoader; property: "opacity"; to: 0; duration: 75; easing.type: Easing.InQuad }
                PropertyAction {}
                NumberAnimation { target: pageLoader; property: "opacity"; to: 1; duration: 135; easing.type: Easing.OutCubic }
                onRunningChanged: if (!running) pageLoader.opacity = 1
            }
        }
    }
    Shortcut {
        sequences: [StandardKey.Back]
        enabled: toolbar.hasBack
        onActivated: pageLoader.page.goBack()
    }
}
