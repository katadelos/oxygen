import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Oxygen as App

SurfacePage {
    title: qsTr("Settings")
    showBack: false

    Section {
        title: qsTr("General")

        RowLayout {
            Layout.fillWidth: true; Layout.minimumHeight: Theme.rowHeight
            Layout.leftMargin: 6; Layout.rightMargin: 6
            spacing: 16
            SettingLabel { Layout.fillWidth: true; text: qsTr("Language") }
            FormPicker {
                objectName: "settingsLanguagePicker"
                Layout.preferredWidth: 166
                model: oxygen.preferences.languages
                textRole: "name"; valueRole: "code"; currentValue: oxygen.preferences.language
                onActivated: {
                    if (oxygen.preferences.setLanguage(currentValue))
                        oxygen.preferences.acceptLanguage();
                }
                Accessible.name: qsTr("Language")
            }
        }
        Divider {}
        NavigationRow {
            objectName: "settingsAboutButton"
            text: qsTranslate("CreditsPage", "About Oxygen")
            onClicked: oxygen.surface = App.Surface.Credits
        }
    }

    Section {
        title: qsTr("Kindle setup")

        NavigationRow {
            id: advanced
            objectName: "advancedSettingsButton"
            text: qsTr("Advanced settings")
            detail: checked ? "" : qsTr("Unlock method, bundle server and storage preparation.")
            checkable: true
            Accessible.expandable: true; Accessible.expanded: checked
            Keys.onLeftPressed: event => {
                if (checked) checked = false;
                else event.accepted = false;
            }
            Keys.onRightPressed: event => {
                if (!checked) checked = true;
                else event.accepted = false;
            }
        }
        Divider { visible: advanced.checked }
        GridLayout {
            id: fields
            readonly property bool stacked: width < 570
            visible: advanced.checked
            Layout.fillWidth: true; Layout.minimumWidth: 0
            Layout.leftMargin: 6; Layout.rightMargin: 6; Layout.topMargin: 14
            columns: stacked ? 1 : 2
            columnSpacing: 20; rowSpacing: stacked ? 8 : 16

            HelpText {
                visible: oxygen.settingsLocked
                Layout.columnSpan: fields.columns
                text: qsTr("Setup options are fixed once installation has started.")
            }
            SettingLabel {
                text: qsTr("Unlock method")
                Layout.alignment: Qt.AlignLeft | Qt.AlignTop
                Layout.preferredWidth: fields.stacked ? -1 : 150
                Layout.topMargin: fields.stacked ? 0 : 9
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 6
                FormPicker {
                    id: methodPicker
                    readonly property var choice: currentIndex >= 0 ? model[currentIndex] : null
                    Layout.fillWidth: true; Layout.minimumWidth: 0
                    model: oxygen.selection.methods; textRole: "name"; valueRole: "id"
                    enabled: !oxygen.settingsLocked && model.length > 1
                    currentValue: oxygen.selection.selectedMethod
                    displayText: oxygen.selection.selectedMethod ? currentText : oxygen.selection.methodName
                        ? qsTr("Automatic · %1").arg(oxygen.selection.methodName) : qsTr("Automatic")
                    onActivated: oxygen.setSelectedMethod(currentValue)
                    Accessible.name: qsTr("Unlock method")
                    Accessible.description: [methodHelp.visible ? methodHelp.text : "", resetNotice.visible ? resetNotice.text : ""].filter(Boolean).join(" ")
                }
                HelpText {
                    id: methodHelp
                    visible: !!text && (!!oxygen.selection.selectedMethod || !oxygen.selection.methodName)
                    text: methodPicker.choice?.detail || ""
                }
                HelpText {
                    id: resetNotice
                    visible: !!methodPicker.choice?.resetsDevice
                    text: qsTr("This method resets the Kindle and removes its books and settings.")
                    color: Theme.error
                }
            }
            Divider { Layout.columnSpan: fields.columns }
            SettingLabel {
                text: qsTr("Bundle server URL")
                Layout.alignment: Qt.AlignLeft | Qt.AlignTop
                Layout.preferredWidth: fields.stacked ? -1 : 150
                Layout.topMargin: fields.stacked ? 0 : 9
            }
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 6
                TextField {
                    id: bundleUrlField
                    objectName: "bundleUrlField"
                    readonly property string validationMessage: oxygen.preferences.bundleUrlError(text)
                    readonly property bool invalid: text.length > 0 && validationMessage.length > 0
                    Layout.fillWidth: true; Layout.minimumWidth: 0; implicitHeight: Theme.controlHeight
                    enabled: !oxygen.settingsLocked
                    text: oxygen.preferences.bundleUrl
                    placeholderText: qsTr("https://katadelos.gitlab.io/oxygen-bundles/")
                    color: Theme.ink; placeholderTextColor: Theme.secondary
                    font.family: Theme.body; font.pixelSize: Theme.labelSize
                    leftPadding: 13; rightPadding: 13; selectByMouse: true
                    background: Rectangle {
                        radius: Theme.radius; color: bundleUrlField.enabled ? Theme.paper : Theme.disabled
                        border.color: bundleUrlField.invalid ? Theme.error : bundleUrlField.activeFocus ? Theme.accent
                            : bundleUrlField.enabled ? Theme.controlBorder : Theme.border
                        border.width: bundleUrlField.activeFocus || bundleUrlField.invalid ? 2 : 1
                    }
                    onEditingFinished: {
                        if (!invalid && oxygen.setBundleUrl(text))
                            text = Qt.binding(() => oxygen.preferences.bundleUrl);
                    }
                    Accessible.name: qsTr("Bundle server URL")
                    Accessible.description: serverHelp.text
                }
                HelpText {
                    id: serverHelp
                    text: bundleUrlField.invalid ? bundleUrlField.validationMessage
                        : qsTr("Oxygen downloads unlock files from this server. Use HTTPS or the local Oxygen feed.")
                    color: bundleUrlField.invalid ? Theme.error : Theme.secondary
                }
            }
            Divider { Layout.columnSpan: fields.columns }
            CheckRow {
                Layout.columnSpan: fields.columns
                Layout.fillWidth: true; Layout.minimumWidth: 0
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

    Section {
        title: qsTr("Diagnostics")

        NavigationRow {
            objectName: "settingsLogsButton"
            text: qsTranslate("LogsPage", "Logs")
            onClicked: oxygen.surface = App.Surface.Logs
        }
        Divider {}
        SwitchDelegate {
            id: developerMode
            objectName: "developerModeToggle"
            Layout.fillWidth: true; Layout.minimumWidth: 0
            text: qsTranslate("DeveloperPanel", "Developer Mode")
            checked: oxygen.developerMode
            horizontalPadding: 6; verticalPadding: 10
            implicitHeight: Math.max(Theme.rowHeight, implicitContentHeight + topPadding + bottomPadding)
            hoverEnabled: true; focusPolicy: Qt.StrongFocus
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
            onToggled: {
                oxygen.setDeveloperMode(checked);
                if (oxygen.developerMode) oxygen.surface = App.Surface.Developer;
            }
            contentItem: ColumnLayout {
                spacing: Theme.textGap
                SettingLabel { Layout.fillWidth: true; rightPadding: 48; text: developerMode.text }
                HelpText { id: modeHelp; rightPadding: 48; text: qsTr("Preview Oxygen with a simulated Kindle.") }
            }
            indicator: Rectangle {
                x: developerMode.width - width - developerMode.rightPadding
                y: Math.round((developerMode.height - height) / 2)
                width: 34; height: 20; radius: height / 2
                color: developerMode.checked ? Theme.accent : Theme.control
                border.color: developerMode.checked ? Theme.accent : Theme.controlBorder
                Rectangle {
                    x: developerMode.checked ? parent.width - width - 3 : 3
                    anchors.verticalCenter: parent.verticalCenter; width: 14; height: 14; radius: 7
                    color: developerMode.checked ? Theme.paper : Theme.secondary
                }
            }
            background: ControlBackground { targetControl: developerMode }
            Accessible.name: text; Accessible.description: modeHelp.text
        }
        Divider { visible: oxygen.developerMode }
        NavigationRow {
            objectName: "developerControlsButton"
            visible: oxygen.developerMode
            text: qsTranslate("Main", "Developer controls")
            onClicked: oxygen.surface = App.Surface.Developer
        }
    }

    component Section: ColumnLayout {
        id: section
        required property string title
        Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 0
        Text {
            Layout.fillWidth: true; Layout.bottomMargin: 6
            text: section.title; textFormat: Text.PlainText; wrapMode: Text.Wrap
            color: Theme.ink; font.family: Theme.display; font.pixelSize: Theme.sectionSize
            font.weight: Font.DemiBold; Accessible.role: Accessible.Heading
        }
    }
    component Divider: Rectangle {
        Layout.fillWidth: true; implicitHeight: 1; color: Theme.divider; Accessible.ignored: true
    }
    component SettingLabel: Text {
        Layout.minimumWidth: 0; textFormat: Text.PlainText; wrapMode: Text.Wrap
        color: Theme.ink; font.family: Theme.body; font.pixelSize: Theme.bodySize; font.weight: Font.Medium
        verticalAlignment: Text.AlignVCenter
    }
    component HelpText: Text {
        Layout.fillWidth: true; Layout.minimumWidth: 0; textFormat: Text.PlainText
        color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.labelSize
        wrapMode: Text.Wrap; lineHeight: 1.12
    }
    component NavigationRow: ItemDelegate {
        id: link
        property string detail: ""
        Layout.fillWidth: true; Layout.minimumWidth: 0
        implicitHeight: Math.max(Theme.rowHeight, implicitContentHeight + topPadding + bottomPadding)
        horizontalPadding: 6; verticalPadding: 10
        hoverEnabled: true; focusPolicy: Qt.StrongFocus
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
        contentItem: RowLayout {
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: Theme.textGap
                SettingLabel { Layout.fillWidth: true; text: link.text }
                HelpText { visible: !!link.detail; text: link.detail }
            }
            Text {
                text: "›"; color: Theme.secondary; font.family: Theme.body; font.pixelSize: Theme.sectionSize
                rotation: link.checkable ? (link.checked ? -90 : 90) : 0
                Accessible.ignored: true
            }
        }
        background: ControlBackground { targetControl: link }
        Accessible.name: text; Accessible.description: detail
    }
}
