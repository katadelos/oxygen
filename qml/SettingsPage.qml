import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Templates as Templates
import Oxygen as App

SurfacePage {
    id: root
    title: qsTr("Settings")
    showBack: false
    maxContentWidth: Theme.workspaceWidth

    readonly property var selectedChoice: methodPicker.model[methodPicker.currentIndex] || ({})

    SettingsGroup {
        RowLayout {
            Layout.fillWidth: true; Layout.minimumHeight: Theme.rowHeight
            Layout.leftMargin: Theme.panelInset; Layout.rightMargin: Theme.panelInset
            spacing: 16
            SettingLabel { text: qsTr("Language") }
            FormPicker {
                objectName: "settingsLanguagePicker"
                Layout.preferredWidth: 152
                model: oxygen.preferences.languages
                textRole: "name"; valueRole: "code"
                currentValue: oxygen.preferences.language
                onActivated: {
                    if (oxygen.preferences.setLanguage(currentValue))
                        oxygen.preferences.acceptLanguage();
                }
                Accessible.name: qsTr("Language")
            }
            Item { Layout.fillWidth: true }
        }
        SettingsDivider {}
        SettingsRow {
            objectName: "settingsLogsButton"
            text: qsTranslate("LogsPage", "Logs")
            onClicked: oxygen.surface = App.Surface.Logs
        }
        SettingsDivider {}
        SettingsRow {
            objectName: "settingsAboutButton"
            lastRow: true
            text: qsTranslate("CreditsPage", "About Oxygen")
            onClicked: oxygen.surface = App.Surface.Credits
        }
    }
    SettingsGroup {
        SwitchDelegate {
            id: developerMode
            objectName: "developerModeToggle"
            Layout.fillWidth: true
            text: qsTranslate("DeveloperPanel", "Developer Mode")
            checked: oxygen.developerMode
            hoverEnabled: true; focusPolicy: Qt.StrongFocus
            horizontalPadding: Theme.panelInset
            implicitHeight: Math.max(Theme.rowHeight, contentItem.implicitHeight + Theme.panelInset)
            onToggled: {
                oxygen.setDeveloperMode(checked);
                if (oxygen.developerMode)
                    oxygen.surface = App.Surface.Developer;
            }
            contentItem: SettingLabel {
                text: developerMode.text; rightPadding: 48
            }
            indicator: Rectangle {
                x: developerMode.width - width - developerMode.rightPadding
                y: Math.round((developerMode.height - height) / 2)
                width: 34; height: 20; radius: 10
                color: developerMode.checked ? Theme.accent : Theme.control
                border.color: developerMode.checked ? Theme.accent : Theme.controlBorder
                Rectangle {
                    x: developerMode.checked ? parent.width - width - 3 : 3
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14; radius: 7
                    color: developerMode.checked ? Theme.paper : Theme.secondary
                }
            }
            background: SettingsRowBackground { control: developerMode; firstRow: true }
            Accessible.name: text
        }
        SettingsDivider { visible: oxygen.developerMode }
        SettingsRow {
            objectName: "developerControlsButton"
            visible: oxygen.developerMode
            text: qsTranslate("Main", "Developer controls")
            onClicked: oxygen.surface = App.Surface.Developer
        }
        SettingsDivider {}
        SettingsRow {
            id: advanced
            objectName: "advancedSettingsButton"
            text: qsTr("Advanced settings")
            lastRow: !checked
            checkable: true
            Accessible.checkable: true
            Accessible.checked: checked
        }
        SettingsDivider { visible: advanced.checked }
        ColumnLayout {
            visible: advanced.checked
            Layout.fillWidth: true; Layout.maximumWidth: 600; Layout.alignment: Qt.AlignLeft
            Layout.margins: Theme.panelInset
            spacing: Theme.sectionGap

            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.textGap
                SettingLabel { Layout.fillWidth: true; text: qsTr("Unlock method") }
                FormPicker {
                    id: methodPicker
                    Layout.fillWidth: true; Layout.topMargin: Theme.textGap
                    model: oxygen.selection.methods; textRole: "name"; valueRole: "id"
                    enabled: !oxygen.settingsLocked && model.length > 1
                    currentValue: oxygen.selection.selectedMethod
                    displayText: oxygen.selection.selectedMethod ? currentText : oxygen.selection.methodName
                        ? qsTr("Automatic · %1").arg(oxygen.selection.methodName) : qsTr("Automatic")
                    onActivated: oxygen.setSelectedMethod(currentValue)
                    Accessible.name: qsTr("Unlock method")
                }
                HelpText {
                    visible: oxygen.settingsLocked
                    text: qsTr("Setup options are fixed once installation has started.")
                }
                HelpText {
                    visible: text.length > 0 && (!!oxygen.selection.selectedMethod || !oxygen.selection.methodName)
                    text: root.selectedChoice.detail || ""
                }
                HelpText {
                    visible: !!root.selectedChoice.resetsDevice
                    text: qsTr("This method resets the Kindle and removes its books and settings.")
                    color: Theme.error
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.textGap
                SettingLabel { Layout.fillWidth: true; text: qsTr("Bundle server URL") }
                TextField {
                    id: bundleUrlField
                    objectName: "bundleUrlField"
                    readonly property string validationMessage: oxygen.preferences.bundleUrlError(text)
                    readonly property bool invalid: text.length > 0 && validationMessage.length > 0
                    Layout.fillWidth: true; Layout.topMargin: Theme.textGap
                    implicitHeight: Theme.controlHeight
                    text: oxygen.preferences.bundleUrl
                    placeholderText: qsTr("http://192.168.1.109:80/oxygen-bundles/")
                    enabled: !oxygen.settingsLocked
                    color: Theme.ink; placeholderTextColor: Theme.secondary
                    font.family: Theme.body; font.pixelSize: Theme.labelSize
                    leftPadding: 14; rightPadding: 14; selectByMouse: true
                    background: Rectangle {
                        color: bundleUrlField.enabled ? Theme.paper : Theme.disabled; radius: Theme.radius
                        border.color: bundleUrlField.invalid ? Theme.error : bundleUrlField.activeFocus ? Theme.accent
                            : bundleUrlField.enabled ? Theme.controlBorder : Theme.border
                        border.width: bundleUrlField.activeFocus || bundleUrlField.invalid ? 2 : 1
                    }
                    onEditingFinished: {
                        if (text.length === 0 || !validationMessage.length) {
                            if (oxygen.setBundleUrl(text)) text = oxygen.preferences.bundleUrl;
                        }
                    }
                    Accessible.name: qsTr("Bundle server URL")
                }
                HelpText {
                    text: bundleUrlField.invalid ? bundleUrlField.validationMessage
                        : qsTr("Oxygen downloads unlock files from this server. Use HTTPS or the local Oxygen feed.")
                    color: bundleUrlField.invalid ? Theme.error : Theme.secondary
                }
            }
            CheckRow {
                Layout.fillWidth: true
                padding: 0
                text: qsTr("Skip filler preparation")
                detail: qsTr("For networks that block automatic updates, or advanced workflows. Downloaded updates are still removed.")
                    + "\n" + oxygen.selection.fillerDetail
                checked: oxygen.preferences.skipFiller
                enabled: !oxygen.settingsLocked
                onToggled: oxygen.setSkipFiller(checked)
            }
        }
    }

    component SettingLabel: Text {
        font.family: Theme.body; font.weight: Font.DemiBold; font.pixelSize: Theme.keySize
        textFormat: Text.PlainText; color: Theme.ink
        wrapMode: Text.Wrap; lineHeightMode: Text.FixedHeight; lineHeight: 22
        verticalAlignment: Text.AlignVCenter
    }
    component HelpText: Text {
        Layout.fillWidth: true; Layout.minimumWidth: 0
        font.family: Theme.body; font.pixelSize: Theme.labelSize
        textFormat: Text.PlainText; color: Theme.secondary
        wrapMode: Text.Wrap; lineHeightMode: Text.FixedHeight; lineHeight: 20
    }
    component SettingsGroup: Rectangle {
        default property alias rows: groupLayout.data
        Layout.fillWidth: true
        implicitHeight: groupLayout.implicitHeight + 2
        radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border
        data: ColumnLayout {
            id: groupLayout
            anchors.fill: parent; anchors.margins: 1
            spacing: 0
        }
    }
    component SettingsDivider: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1; color: Theme.divider
    }
    component SettingsRowBackground: Rectangle {
        required property Templates.AbstractButton control
        property bool firstRow: false
        property bool lastRow: false
        topLeftRadius: firstRow ? Theme.panelRadius - 1 : 0
        topRightRadius: topLeftRadius
        bottomLeftRadius: lastRow ? Theme.panelRadius - 1 : 0
        bottomRightRadius: bottomLeftRadius
        color: control.down ? Theme.pressed : control.hovered ? Theme.control : "transparent"
        Rectangle {
            anchors.fill: parent; anchors.margins: 2
            visible: parent.control.visualFocus
            radius: Theme.radius; color: "transparent"; border.width: 2; border.color: Theme.accent
        }
    }
    component SettingsRow: ItemDelegate {
        id: row
        property bool lastRow: false
        Layout.fillWidth: true
        implicitHeight: Math.max(Theme.rowHeight, contentItem.implicitHeight + Theme.panelInset)
        horizontalPadding: Theme.panelInset
        hoverEnabled: true; focusPolicy: Qt.StrongFocus
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        contentItem: RowLayout {
            spacing: 12
            SettingLabel {
                Layout.fillWidth: true; Layout.minimumWidth: 0
                text: row.text
            }
            Text {
                text: "›"; color: Theme.secondary
                font.family: Theme.body; font.pixelSize: Theme.sectionSize
                rotation: row.checkable ? row.checked ? -90 : 90 : 0
                Accessible.ignored: true
            }
        }
        background: SettingsRowBackground { control: row; lastRow: row.lastRow }
        Accessible.name: text
    }
}
