pragma Singleton
import QtQuick

QtObject {
    readonly property color ink: "#222222"
    readonly property color secondary: "#666666"
    readonly property color paper: "#ffffff"
    readonly property color control: "#eeeeee"
    readonly property color pressed: "#dddddd"
    readonly property color border: "#deded9"
    readonly property color divider: "#e8e8e3"
    readonly property color error: "#b3261e"
    readonly property string display: "Inter"
    readonly property string body: "Inter"
    readonly property string monospace: Qt.platform.os === "osx" ? "Menlo"
        : Qt.platform.os === "windows" ? "Consolas" : "monospace"
    readonly property int radius: 4
    readonly property int pageWidth: 700
    readonly property int homeWidth: 800
    readonly property int pageTop: 32
    readonly property int pageGutter: 32
    readonly property int titleSize: 30
    readonly property int sectionSize: 20
    readonly property int bodySize: 16
    readonly property int captionSize: 14
    readonly property int controlHeight: 44
}
