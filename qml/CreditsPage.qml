import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    title: qsTr("About Oxygen")
    description: qsTr("Kindle setup and storage tools. Version %1.").arg(Qt.application.version)

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 32
        CreditsSection {
            heading: qsTr("Built on open source")
            entries: [
                {name: "Kindle Modding", credit: qsTr("Compatibility data and Kindle research.") + " <a href='https://kindlemodding.org/'>" + qsTr("Project") + "</a>"},
                {name: "KindleTool", credit: qsTr("Device identifiers by NiLuJe and contributors.") + " <a href='https://github.com/NiLuJe/KindleTool'>" + qsTr("Project") + "</a>"},
                {name: "K2 · KOReader", credit: qsTr("KOReader installation conventions adapted from K2 by katadelos (MIT). KOReader by the KOReader contributors.")},
                {name: "Inter", credit: qsTr("© 2016 The Inter Project Authors. SIL Open Font License 1.1.") + " <a href='https://github.com/rsms/inter/blob/master/LICENSE.txt'>" + qsTr("License") + "</a>"}
            ]
        }
        CreditsSection {
            heading: qsTr("Unlock methods and research")
            entries: [
                {name: "WinterBreak2", credit: "Scam.Net · Penguins184"},
                {name: "SpiderCat", credit: "sparklerfish"},
                {name: "KindleBreak", credit: "tryol"},
                {name: "K5 jailbreak", credit: "NiLuJe · yifanlu · yossarian17"},
                {name: "KindleDrip", credit: "Yogev Bar-On"}
            ]
        }
    }

    component CreditsSection: ColumnLayout {
        id: section
        required property string heading
        required property var entries
        Layout.fillWidth: true
        spacing: 12

        Text {
            text: section.heading
            Layout.fillWidth: true
            Layout.bottomMargin: 3
            font.family: Theme.display; font.weight: Font.DemiBold; font.pixelSize: Theme.sectionSize
            color: Theme.ink; wrapMode: Text.WordWrap
            Accessible.role: Accessible.Heading
        }
        Repeater {
            model: section.entries
            delegate: GridLayout {
                id: row
                required property var modelData
                Layout.fillWidth: true
                columns: width >= 480 ? 2 : 1
                columnSpacing: 20; rowSpacing: 3
                Text {
                    text: row.modelData.name
                    Layout.preferredWidth: row.columns === 2 ? 148 : -1
                    Layout.alignment: Qt.AlignTop
                    font.family: Theme.body; font.weight: Font.Medium; font.pixelSize: Theme.bodySize
                    color: Theme.ink; wrapMode: Text.WordWrap
                }
                Text {
                    text: row.modelData.credit
                    Layout.fillWidth: true
                    textFormat: Text.StyledText
                    font.family: Theme.body; font.pixelSize: Theme.bodySize
                    color: Theme.secondary; linkColor: Theme.accent
                    wrapMode: Text.WordWrap
                    lineHeight: 22; lineHeightMode: Text.FixedHeight
                    onLinkActivated: link => { if (link.startsWith("https://")) Qt.openUrlExternally(link); }
                }
            }
        }
    }
}
