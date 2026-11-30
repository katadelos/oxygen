import QtQuick
import Oxygen as App
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    readonly property var progress: oxygen.jobs.progress
    readonly property bool creatingFiller: oxygen.jobs.filler.busy && oxygen.jobs.filler.action === App.Filler.Create
    property bool uploading: false
    property string taskName: qsTranslate("FillerProgress", "Filler file progress")
    visible: creatingFiller
    spacing: 10

    function size(bytes) {
        if (!creatingFiller)
            return bytes >= 1000000 ? (bytes / 1000000).toFixed(1) + " MB" : Math.round(bytes / 1000) + " KB";
        return bytes >= 1000000000 ? (bytes / 1000000000).toFixed(1) + " GB" : Math.round(bytes / 1000000) + " MB";
    }
    function estimate(seconds) {
        if (seconds < 0) return qsTranslate("FillerProgress", "Estimating time…");
        if (seconds < 60) return qsTranslate("FillerProgress", "Less than a minute remaining");
        if (seconds < 3600) return qsTranslate("FillerProgress", "About %1 min remaining").arg(Math.ceil(seconds / 60));
        return qsTranslate("FillerProgress", "About %1 hr remaining").arg((seconds / 3600).toFixed(1));
    }

    ProgressBar {
        id: bar
        Layout.fillWidth: true
        from: 0; to: Math.max(1, root.progress.total); value: root.progress.completed
        indeterminate: root.progress.total <= 0
        background: Rectangle { implicitHeight: 6; radius: 3; color: Theme.border }
        contentItem: Item {
            implicitHeight: 6; clip: true
            Rectangle {
                property real phase: 0
                width: bar.indeterminate ? parent.width / 4 : bar.visualPosition * parent.width
                x: bar.indeterminate ? phase * (parent.width - width) : 0
                height: parent.height; radius: height / 2; color: Theme.accent
                SequentialAnimation on phase {
                    loops: Animation.Infinite
                    running: Theme.animate && root.visible && bar.indeterminate && !oxygen.jobs.filler.cancelling
                    NumberAnimation { from: 0; to: 1; duration: 950; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1; to: 0; duration: 950; easing.type: Easing.InOutSine }
                }
            }
        }
        Accessible.name: root.taskName
        Accessible.description: transferLabel.text
    }
    RowLayout {
        visible: root.progress.total > 0
        Layout.fillWidth: true
        spacing: 16
        Text {
            id: transferLabel
            text: root.progress.total <= 0 ? "" : (root.creatingFiller ? qsTranslate("FillerProgress", "%1 of %2")
                  : root.uploading ? qsTranslate("WizardPage", "%1 of %2 transferred")
                  : qsTranslate("WizardPage", "%1 of %2 downloaded"))
                .arg(root.size(root.progress.completed)).arg(root.size(root.progress.total))
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
            color: Theme.secondary
        }
        Item { Layout.fillWidth: true }
        Text {
            visible: root.creatingFiller && !oxygen.jobs.filler.cancelling
            text: root.estimate(root.progress.etaSeconds)
            font.family: Theme.body; font.styleName: "Regular"; font.pixelSize: Theme.captionSize
            color: Theme.secondary
        }
    }
}
