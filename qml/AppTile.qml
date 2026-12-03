pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: tile
    required property var app
    property int size: 40
    property bool outlined: false
    implicitWidth: size; implicitHeight: size
    Accessible.ignored: true

    Image {
        id: artwork
        property string loadedFor: ""
        anchors.fill: parent
        source: tile.app?.iconUrl || ""
        sourceSize.height: Math.ceil(tile.size * Screen.devicePixelRatio)
        fillMode: Image.PreserveAspectFit
        retainWhileLoading: loadedFor !== "" && loadedFor === tile.app?.id
        onStatusChanged: if (status === Image.Ready) loadedFor = tile.app?.id || ""
    }
    Loader {
        anchors.fill: parent
        active: !tile.app?.iconUrl || artwork.status === Image.Error
        sourceComponent: Rectangle {
            id: placeholder
            readonly property color ink: {
                const category = tile.app?.categoryId || "";
                switch (category) {
                case "Reading": return "#32765a";
                case "Device tools": return "#785398";
                case "Customisation": return "#9a4f70";
                case "Terminal tools": return "#327381";
                case "Programming languages": return "#565ba1";
                case "Development": return "#986428";
                case "Utilities": return "#436ca4";
                }
                if (!category) return Theme.secondary;
                let hue = 0;
                for (let i = 0; i < category.length; ++i)
                    hue = (31 * hue + category.charCodeAt(i)) % 360;
                return Qt.hsla(hue / 360, 0.4, 0.36, 1);
            }
            radius: Math.round(tile.size * 0.22)
            color: Qt.tint(Theme.paper, Qt.alpha(ink, 0.15))
            border.width: tile.outlined ? 1 : 0; border.color: Qt.alpha(ink, 0.16)
            AppIcon {
                anchors.centerIn: parent
                appId: tile.app?.id || ""; stroke: placeholder.ink
                scale: tile.size / 40
            }
        }
    }
}
