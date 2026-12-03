pragma Singleton
import QtQuick

QtObject {
    readonly property color ink: "#20252d"
    readonly property color secondary: "#536070"
    readonly property color paper: "#ffffff"
    readonly property color canvas: "#f7f8fa"
    readonly property color sidebar: "#f1f3f5"
    readonly property color control: "#eef1f5"
    readonly property color pressed: "#dde4ef"
    readonly property color disabled: "#e4e8ef"
    readonly property color border: "#d5dbe3"
    readonly property color divider: "#e1e5eb"
    readonly property color controlBorder: "#748295"
    readonly property color accent: "#3159ad"
    readonly property color tint: "#eaf0fc"
    readonly property color navSelection: "#e2e9f7"
    readonly property color success: "#286646"
    readonly property color error: "#a13737"
    readonly property bool animate: Qt.MotionPreference === undefined
        || Application.styleHints.accessibility?.motionPreference !== Qt.MotionPreference.ReducedMotion
    readonly property string display: "Inter"
    readonly property string body: "Inter"
    readonly property string monospace: Qt.platform.os === "osx" ? "Menlo"
        : Qt.platform.os === "windows" ? "Consolas" : "monospace"
    readonly property int radius: 6
    readonly property int panelRadius: 9
    readonly property int panelInset: 20
    readonly property int textGap: 4
    readonly property int sectionGap: 24
    readonly property int rowHeight: 52
    readonly property int appRowHeight: 78
    readonly property int featuredAppRowHeight: 100
    readonly property int pageWidth: 700
    readonly property int workspaceWidth: 960
    readonly property int pageTop: 30
    readonly property int pageGutter: 36
    readonly property int titleSize: 24
    readonly property int sectionSize: 19
    readonly property int keySize: 16
    readonly property int bodySize: 15
    readonly property int labelSize: 14
    readonly property int captionSize: 13
    readonly property int controlHeight: 40
}
