import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    title: qsTr("About Oxygen")
    description: qsTr("Kindle setup and storage tools. Version %1.").arg(Qt.application.version)
    backLabel: qsTr("Home")
    ColumnLayout {
        Layout.fillWidth: true; spacing: 18
        Text { text: qsTr("Built on open source"); font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize; color: Theme.ink }
        Repeater {
            model: [
                {name: "Kindle Modding", credit: qsTr("Compatibility data and Kindle research.") + " <a href='https://kindlemodding.org/'>" + qsTr("Project") + "</a>"},
                {name: "KindleTool", credit: qsTr("Device identifiers by NiLuJe and contributors.") + " <a href='https://github.com/NiLuJe/KindleTool'>" + qsTr("Project") + "</a>"},
                {name: "K2 · KOReader", credit: qsTr("KOReader installation conventions adapted from K2 by katadelos (MIT). KOReader by the KOReader contributors.")},
                {name: "Inter", credit: qsTr("© 2016 The Inter Project Authors. SIL Open Font License 1.1.") + " <a href='https://github.com/rsms/inter/blob/master/LICENSE.txt'>" + qsTr("License") + "</a>"}
            ]
            delegate: CreditRow { required property var modelData; name: modelData.name; credit: modelData.credit; Layout.fillWidth: true }
        }
        Text { text: qsTr("Unlock methods and research"); font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.sectionSize; color: Theme.ink }
        Repeater {
            model: [
                {name: "WinterBreak2", credit: "Scam.Net · Penguins184"}, {name: "SpiderCat", credit: "sparklerfish"},
                {name: "KindleBreak", credit: "tryol"}, {name: "K5 jailbreak", credit: "NiLuJe · yifanlu · yossarian17"},
                {name: "KindleDrip", credit: "Yogev Bar-On"}
            ]
            delegate: CreditRow { required property var modelData; name: modelData.name; credit: modelData.credit; Layout.fillWidth: true }
        }
    }
    component CreditRow: RowLayout {
        property string name
        property string credit
        spacing: 24
        Text { text: parent.name; Layout.preferredWidth: 160; Layout.alignment: Qt.AlignTop; font.family: Theme.body; font.styleName: "Medium"; font.pixelSize: Theme.bodySize; color: Theme.ink; wrapMode: Text.WordWrap }
        Text {
            text: parent.credit; textFormat: Text.StyledText; Layout.fillWidth: true
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.bodySize
            color: Theme.secondary; linkColor: Theme.ink; wrapMode: Text.WordWrap; lineHeight: 1.4
            onLinkActivated: link => { if (link.startsWith("https://")) Qt.openUrlExternally(link); }
        }
    }
}
