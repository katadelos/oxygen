import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: root
    objectName: "languageSelection"
    title: qsTr("Language")
    function goBack() { oxygen.preferences.acceptLanguage(); }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        Repeater {
            model: oxygen.preferences.languages
            delegate: RadioButton {
                id: language
                required property var modelData
                objectName: "language-" + modelData.code
                Layout.fillWidth: true
                implicitHeight: 52
                checked: oxygen.preferences.language === modelData.code
                hoverEnabled: true; focusPolicy: Qt.StrongFocus
                text: modelData.name
                padding: 12; leftPadding: 44
                onClicked: oxygen.preferences.setLanguage(modelData.code)
                contentItem: Text {
                    text: language.text
                    font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
                    color: Theme.ink; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
                }
                indicator: Rectangle {
                    x: 12; y: Math.round((language.height - height) / 2)
                    width: 19; height: 19; radius: width / 2
                    color: Theme.paper; border.color: Theme.ink
                    Rectangle {
                        anchors.centerIn: parent
                        width: 9; height: 9; radius: width / 2
                        visible: language.checked; color: Theme.ink
                    }
                }
                background: ControlBackground { targetControl: language }
                Accessible.name: text
            }
        }
    }
    ActionButton {
        objectName: "language-continue"
        primary: true; text: qsTr("Done")
        onClicked: oxygen.preferences.acceptLanguage()
    }
}
