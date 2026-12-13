import QtQuick

Image {
    required property var app
    property string loadedFor: ""
    readonly property bool missing: status === Image.Null || status === Image.Error

    fillMode: Image.PreserveAspectFit
    retainWhileLoading: loadedFor !== "" && loadedFor === app?.id
    onStatusChanged: if (status === Image.Ready) loadedFor = app?.id || ""
}
