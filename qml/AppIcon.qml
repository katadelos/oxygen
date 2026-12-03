import QtQuick

Image {
    id: icon
    required property string appId
    property color stroke: Theme.accent
    width: 24; height: 24
    sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * scale),
                        Math.ceil(height * Screen.devicePixelRatio * scale))
    fillMode: Image.PreserveAspectFit
    Accessible.ignored: true
    readonly property string outline: {
        switch (icon.appId) {
        case "koreader":
            return "M12 6.5 C9 4.4 5.9 4.3 3 5.2 V18 C6.1 17.2 9.1 17.6 12 19.6 C14.9 17.6 17.9 17.2 21 18 V5.2 C18.1 4.3 15 4.4 12 6.5 V19.6";
        case "kindle-epub":
            return "M6 3.5 H13.5 L18 8 V20.5 H6 Z M13.5 3.5 V8 H18 M9 12 H15 M9 15.5 H13.5";
        case "k2":
            return "M12 2.7 L20.8 7.3 V16.8 L12 21.3 3.2 16.8 V7.3 Z M3.2 7.3 L12 12 20.8 7.3 M12 12 V21.3 M7.5 5 L16.2 9.6";
        case "kppmods":
            return "M3 6 H8 M12 6 H21 M3 12 H14 M18 12 H21 M3 18 H6 M10 18 H21 M8 6 A2 2 0 1 0 12 6 A2 2 0 1 0 8 6 M14 12 A2 2 0 1 0 18 12 A2 2 0 1 0 14 12 M6 18 A2 2 0 1 0 10 18 A2 2 0 1 0 6 18";
        case "kuala":
            return "M4 4 H10 V10 H4 Z M4 14 H10 V20 H4 Z M14 14 H20 V20 H14 Z M14 10 L20 4 M15 4 H20 V9";
        case "kterm":
            return "M4.5 4.5 H19.5 Q21 4.5 21 6 V18 Q21 19.5 19.5 19.5 H4.5 Q3 19.5 3 18 V6 Q3 4.5 4.5 4.5 Z M6.7 9 L10 12 6.7 15 M13 15 H17";
        case "nano":
            return "M4 20 L5.2 15 16.7 3.5 Q17.6 2.6 18.4 3.5 L20.5 5.6 Q21.4 6.4 20.5 7.3 L9 18.8 Z M14.8 5.4 L18.6 9.2 M12 20 H20";
        case "htop":
            return "M3.5 20 H20.5 M5 17 V11 H8 V17 Z M10.5 17 V4.5 H13.5 V17 Z M16 17 V8 H19 V17 Z";
        case "tmux":
            return "M4.5 4.5 H19.5 Q21 4.5 21 6 V18 Q21 19.5 19.5 19.5 H4.5 Q3 19.5 3 18 V6 Q3 4.5 4.5 4.5 Z M11 4.5 V19.5 M11 12 H21";
        default:
            return "M4 5 H20 V19 H4 Z M4 9 H20";
        }
    }
    // A shared SVG image is rasterised once per glyph, size and colour.
    source: "data:image/svg+xml," + encodeURIComponent(
        '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24">'
        + '<path fill="none" stroke="' + stroke + '" stroke-width="1.5" stroke-linecap="round"'
        + ' stroke-linejoin="round" d="' + outline + '"/></svg>')
}
