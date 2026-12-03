import QtQuick
import QtQuick.Controls

Menu {
    popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    padding: 6; margins: 8
    width: {
        let natural = 164;
        for (let i = 0; i < count; ++i)
            natural = Math.max(natural, itemAt(i).implicitWidth + leftPadding + rightPadding);
        const windowWidth = Overlay.overlay?.width;
        return windowWidth ? Math.min(Math.ceil(natural), windowWidth - 2 * margins) : Math.ceil(natural);
    }
    function toggleBelow(button: Item) {
        if (visible) close();
        else popup(button, button.width - width, button.height + 4);
    }
    background: MenuSurface {}
}
