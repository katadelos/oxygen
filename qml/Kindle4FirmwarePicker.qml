import QtQuick

FormPicker {
    id: picker
    objectName: "firmwarePicker"
    readonly property string deviceId: oxygen.devices.current.id
    model: oxygen.devices.firmwareVersions(oxygen.selection.modelId)
    currentIndex: model.indexOf(oxygen.selection.firmware)
    displayText: currentIndex < 0 ? qsTranslate("WizardPage", "Choose your firmware version") : currentText
    Accessible.name: qsTranslate("WizardPage", "Firmware version")
    onDeviceIdChanged: if (popup?.visible) popup.close()
    onActivated: oxygen.setDevice(oxygen.selection.modelId, currentText)
}
