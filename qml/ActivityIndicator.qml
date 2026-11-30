import QtQuick
import QtQuick.Controls

BusyIndicator {
    id: control
    implicitWidth: 22; implicitHeight: 22
    padding: 0
    running: visible
    Accessible.ignored: true
    contentItem: Canvas {
        onPaint: {
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.lineWidth = 2; ctx.lineCap = "round";
            ctx.strokeStyle = Theme.accent;
            ctx.beginPath();
            ctx.arc(width / 2, height / 2, 8, 0, Math.PI * 1.4);
            ctx.stroke();
        }
        RotationAnimator on rotation {
            from: 0; to: 360; duration: 900
            loops: Animation.Infinite; running: control.running && Theme.animate
        }
    }
}
