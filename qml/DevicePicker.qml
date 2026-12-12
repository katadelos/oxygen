import QtQuick

FormPicker {
    visible: oxygen.devices.count > 1
    model: oxygen.readerChoices
    textRole: "label"
    valueRole: "id"
    currentValue: oxygen.devices.current.id
    displayText: currentIndex < 0 ? qsTranslate("HomePage", "Choose a connected Kindle") : currentText
    onActivated: oxygen.devices.select(currentValue)
    Accessible.name: qsTranslate("HomePage", "Connected Kindle")
}
