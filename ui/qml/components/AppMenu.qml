import QtQuick
import QtQuick.Controls
import Zabot

// Menu suspenso no estilo do app. Use `AppMenuItem` dentro.
Menu {
    id: root
    padding: 6
    implicitWidth: 240
    background: Rectangle {
        implicitWidth: 240
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }
}
