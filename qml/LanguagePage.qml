import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    objectName: "languageSelection"
    title: qsTr("Language")
    showBack: false
    maxContentWidth: 780

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: choices.implicitHeight + 12
        color: Theme.paper; border.color: Theme.border; radius: Theme.radius
        GridLayout {
            id: choices
            columns: Math.max(1, Math.floor(width / 170))
            uniformCellWidths: true
            anchors.fill: parent; anchors.margins: 6
            columnSpacing: 2; rowSpacing: 2
            Repeater {
                model: oxygen.preferences.languages
                delegate: RadioButton {
                    id: language
                    required property var modelData
                    objectName: "language-" + modelData.code
                    Layout.fillWidth: true
                    implicitHeight: Math.max(44, contentItem.implicitHeight + 16)
                    checked: oxygen.preferences.language === modelData.code
                    hoverEnabled: true; focusPolicy: Qt.StrongFocus
                    text: modelData.name
                    leftPadding: 44; rightPadding: 12
                    onClicked: oxygen.preferences.setLanguage(modelData.code)
                    contentItem: Text {
                        text: language.text; textFormat: Text.PlainText
                        font.family: Theme.body; font.weight: language.checked ? Font.Medium : Font.Normal
                        font.pixelSize: Theme.bodySize
                        horizontalAlignment: Text.AlignLeft
                        color: Theme.ink; verticalAlignment: Text.AlignVCenter; wrapMode: Text.WordWrap
                    }
                    indicator: Rectangle {
                        x: 12; y: Math.round((language.height - height) / 2)
                        width: 18; height: 18; radius: width / 2
                        color: Theme.paper; border.color: language.checked ? Theme.accent : Theme.controlBorder
                        Rectangle {
                            anchors.centerIn: parent
                            width: 10; height: 10; radius: width / 2
                            visible: language.checked; color: Theme.accent
                        }
                    }
                    background: ControlBackground {
                        targetControl: language
                        baseColor: language.checked ? Theme.tint : "transparent"
                        hoverColor: language.checked ? Theme.tint : Theme.control
                    }
                    Accessible.name: text
                }
            }
        }
    }
    ActionButton {
        objectName: "language-continue"
        primary: true; text: qsTranslate("WizardPage", "Continue")
        onClicked: oxygen.preferences.acceptLanguage()
    }
}
