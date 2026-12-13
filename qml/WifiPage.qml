pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

SurfacePage {
    id: page
    title: qsTranslate("DevicePage", "Wi-Fi networks")
    maxContentWidth: Theme.workspaceWidth
    readonly property string peer: oxygen.jobs.agent.verified && oxygen.jobs.agent.connected
        && oxygen.jobs.agent.session === oxygen.wifiPeer ? oxygen.wifiPeer : ""
    readonly property bool available: !!peer
    property var networks: null
    property string error: ""
    property string notice: ""
    enum Phase { Initializing, Idle, Waiting, Reading, Adding }
    property int phase: WifiPage.Initializing
    readonly property bool adding: phase === WifiPage.Adding

    function refresh() {
        if (!peer || phase !== WifiPage.Idle) return;
        if (oxygen.jobs.busy) {
            phase = WifiPage.Waiting;
            return;
        }
        phase = WifiPage.Reading;
        error = "";
        notice = "";
        oxygen.jobs.readWifi(peer);
    }
    Component.onCompleted: { phase = WifiPage.Idle; refresh(); }
    onPeerChanged: {
        if (phase === WifiPage.Initializing) return;
        form.close();
        networks = null;
        error = "";
        notice = "";
        phase = WifiPage.Idle;
        refresh();
    }
    Connections {
        target: oxygen.jobs
        function onBusyChanged() {
            if (page.phase !== WifiPage.Waiting || oxygen.jobs.busy) return;
            page.phase = WifiPage.Idle;
            page.refresh();
        }
        function onWifiRead(peer, networks, error) {
            if (page.phase !== WifiPage.Reading || peer !== page.peer) return;
            page.phase = WifiPage.Idle;
            page.error = error;
            if (!error) page.networks = networks;
        }
        function onWifiAdded(peer, ssid, networks, error) {
            if (page.phase !== WifiPage.Adding || peer !== page.peer) return;
            page.phase = WifiPage.Idle;
            if (error) { form.feedback = error; return; }
            form.close();
            if (networks.saved) page.networks = networks;
            page.notice = networks.saved?.some(row => row.ssid === ssid)
                ? qsTr("Saved %1 on your Kindle.").arg(ssid)
                : qsTr("The Kindle accepted the network. Refresh to check whether it was saved.");
        }
    }
    headerAction: available ? addAction : null
    Component {
        id: addAction
        ActionButton {
            objectName: "addWifiButton"
            text: qsTr("Add network")
            enabled: !page.adding && !oxygen.jobs.busy
            onClicked: form.openFor("", "wpa2")
        }
    }

    Text {
        Layout.fillWidth: true
        visible: !page.available || !!page.error || !!page.notice || (!page.networks && page.phase === WifiPage.Reading)
        text: !page.available ? qsTranslate("DevicePage", "Connect this Kindle over SSH to manage its networks.")
            : page.error || page.notice || qsTr("Reading Wi-Fi networks…")
        textFormat: Text.PlainText; wrapMode: Text.Wrap
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: page.error ? Theme.error : Theme.secondary
    }
    ActionButton {
        visible: page.available && !!page.error && !page.networks
        Layout.alignment: Qt.AlignLeft
        text: qsTr("Try again"); enabled: !oxygen.jobs.busy
        onClicked: page.refresh()
    }
    NetworkGroup {
        heading: qsTr("Saved networks")
        rows: page.networks?.saved ?? []
        emptyText: qsTr("No saved networks.")
    }
    NetworkGroup {
        heading: qsTr("Nearby networks")
        rows: page.networks?.nearby ?? []
        nearby: true
        emptyText: page.networks?.scanState === "off" ? qsTr("Turn on Wi-Fi on your Kindle to see nearby networks.")
            : page.networks?.scanState === "unavailable" ? qsTr("The Kindle could not scan for networks.")
            : qsTr("No other networks found.")
    }
    component NetworkGroup: ColumnLayout {
        id: group
        required property string heading
        required property var rows
        required property string emptyText
        property bool nearby: false
        Layout.fillWidth: true
        visible: page.available && !!page.networks
        spacing: 8
        RowLayout {
            Layout.fillWidth: true; spacing: 12
            Text {
                Layout.fillWidth: true; text: group.heading; font.family: Theme.display
                font.pixelSize: Theme.sectionSize; font.weight: Font.DemiBold; color: Theme.ink
                Accessible.role: Accessible.Heading
            }
            ActionButton {
                visible: group.nearby; quiet: true
                text: page.phase === WifiPage.Reading ? qsTr("Scanning…") : qsTr("Refresh")
                enabled: !oxygen.jobs.busy; onClicked: page.refresh()
            }
        }
        Pane {
            Layout.fillWidth: true; padding: 0
            background: Rectangle { color: Theme.paper; radius: Theme.panelRadius; border.color: Theme.border }
            contentItem: ColumnLayout {
                spacing: 0
                Text {
                    Layout.fillWidth: true; Layout.margins: Theme.panelInset
                    visible: !group.rows.length; text: group.emptyText
                    wrapMode: Text.Wrap; font.family: Theme.body; color: Theme.secondary; font.pixelSize: Theme.labelSize
                }
                Repeater {
                    model: group.rows
                    delegate: ColumnLayout {
                        id: row
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true; spacing: 0
                        Rectangle {
                            visible: row.index > 0; Layout.fillWidth: true; Layout.leftMargin: Theme.panelInset
                            Layout.rightMargin: Theme.panelInset; implicitHeight: 1; color: Theme.divider
                        }
                        RowLayout {
                            Layout.fillWidth: true; Layout.minimumHeight: Theme.rowHeight
                            Layout.leftMargin: Theme.panelInset; Layout.rightMargin: Theme.panelInset
                            spacing: 12
                            Text {
                                Layout.fillWidth: true; Layout.minimumWidth: 0
                                text: row.modelData.ssid; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere
                                font.family: Theme.body; font.pixelSize: Theme.bodySize; color: Theme.ink
                            }
                            Text {
                                text: {
                                    if (row.modelData.connected) return qsTr("Connected");
                                    if (!row.modelData.supported) return qsTr("Unsupported security");
                                    return row.modelData.security === "open" ? qsTr("Open") : qsTr("Secured");
                                }
                                font.family: Theme.body; font.pixelSize: Theme.captionSize
                                color: row.modelData.connected ? Theme.success : Theme.secondary
                            }
                            ActionButton {
                                visible: group.nearby && row.modelData.supported
                                text: qsTr("Add"); quiet: true; enabled: !oxygen.jobs.busy
                                Accessible.name: qsTr("Add %1").arg(row.modelData.ssid)
                                onClicked: form.openFor(row.modelData.ssid, row.modelData.security)
                            }
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: form
        objectName: "wifiNetworkDialog"
        parent: Overlay.overlay; anchors.centerIn: parent
        width: Math.min(420, parent.width - 48)
        padding: 24; modal: true; focus: true
        closePolicy: page.adding ? Popup.NoAutoClose : Popup.CloseOnEscape
        property string feedback: ""
        property bool discovered: false
        function openFor(ssid, method) {
            discovered = !!ssid; feedback = ""; nameField.text = ssid; passwordField.clear();
            security.currentIndex = Math.max(0, security.indexOfValue(method));
            open();
        }
        readonly property var methods: [{label: "WPA2 Personal", value: "wpa2"}, {label: "WPA Personal", value: "wpa"}, {label: qsTr("Open"), value: "open"}]
        function submit() {
            if (!page.peer || page.phase !== WifiPage.Idle || oxygen.jobs.busy) return;
            const mode = security.currentValue;
            const password = mode === "open" ? "" : passwordField.text;
            feedback = oxygen.jobs.wifiValidationError(nameField.text, mode, password);
            if (feedback) return;
            page.phase = WifiPage.Adding;
            page.notice = "";
            oxygen.jobs.addWifi(page.peer, nameField.text, mode, password);
        }
        onOpened: {
            if (!discovered) nameField.forceActiveFocus();
            else if (passwordField.visible) passwordField.forceActiveFocus();
            else saveButton.forceActiveFocus();
        }
        onClosed: { passwordField.clear(); nameField.clear(); feedback = ""; }
        background: Rectangle { radius: Theme.panelRadius; color: Theme.paper; border.color: Theme.border }
        Overlay.modal: Rectangle { color: "#660d1728" }
        contentItem: ColumnLayout {
            spacing: 8
            Text {
                Layout.fillWidth: true; Layout.bottomMargin: 8
                text: qsTr("Add network"); color: Theme.ink; font.family: Theme.display
                font.weight: Font.DemiBold; font.pixelSize: Theme.sectionSize; Accessible.role: Accessible.Heading
            }
            Label { text: qsTr("Network name"); font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary }
            WifiField {
                id: nameField; objectName: "wifiNetworkName"; maximumLength: 32
                readOnly: form.discovered; enabled: !page.adding
                onTextChanged: form.feedback = ""
                Accessible.name: qsTr("Network name")
            }
            Label { Layout.topMargin: 6; text: qsTr("Security"); font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary }
            FormPicker {
                id: security; Layout.fillWidth: true
                model: form.methods; textRole: "label"; valueRole: "value"; enabled: !page.adding && !form.discovered
                onActivated: { form.feedback = ""; if (currentValue === "open") passwordField.clear(); }
                Accessible.name: qsTr("Security")
            }
            Label {
                visible: passwordField.visible; Layout.topMargin: 6
                text: qsTr("Password"); font.family: Theme.body; font.pixelSize: Theme.labelSize; color: Theme.secondary
            }
            WifiField {
                id: passwordField; objectName: "wifiNetworkPassword"
                visible: security.currentValue !== "open"; enabled: !page.adding; maximumLength: 64
                echoMode: TextInput.Password; inputMethodHints: Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                onTextChanged: form.feedback = ""
                Accessible.name: qsTr("Password"); onAccepted: form.submit()
            }
            Text {
                Layout.fillWidth: true; visible: !!form.feedback; text: form.feedback; textFormat: Text.PlainText
                color: Theme.error; wrapMode: Text.Wrap; font.family: Theme.body; font.pixelSize: Theme.labelSize
                Accessible.role: Accessible.AlertMessage
            }
            RowLayout {
                Layout.fillWidth: true; Layout.topMargin: 12; spacing: 8
                Item { Layout.fillWidth: true }
                ActionButton { text: qsTranslate("ConfirmDialog", "Cancel"); enabled: !page.adding; onClicked: form.close(); }
                ActionButton {
                    id: saveButton; objectName: "saveWifiNetwork"; primary: true
                    text: page.adding ? qsTr("Saving…") : qsTr("Save network")
                    enabled: page.available && !oxygen.jobs.busy && !page.adding; onClicked: form.submit()
                }
            }
        }
    }
    component WifiField: TextField {
        id: field
        Layout.fillWidth: true; implicitHeight: Theme.controlHeight
        leftPadding: 12; rightPadding: 12; selectByMouse: true
        font.family: Theme.body; font.pixelSize: Theme.bodySize
        color: Theme.ink
        background: Rectangle {
            color: field.readOnly ? Theme.canvas : Theme.paper; radius: Theme.radius
            border.width: field.activeFocus ? 2 : 1; border.color: field.activeFocus ? Theme.accent : Theme.controlBorder
        }
    }
}
