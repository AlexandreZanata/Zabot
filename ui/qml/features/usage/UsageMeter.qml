import QtQuick
import Zabot
import "UsageText.js" as UsageText

// Barra fina do uso de uma janela (DEC-228). `percent` < 0 é sem valor: só o trilho.
Rectangle {
    id: root
    property real percent: -1
    readonly property int level: UsageText.level(percent)
    implicitHeight: 4
    implicitWidth: 80
    radius: height / 2
    color: Theme.raised
    Rectangle {
        visible: root.percent >= 0
        height: parent.height
        radius: parent.radius
        width: Math.max(root.percent > 0 ? height : 0, parent.width * Math.min(100, Math.max(0, root.percent)) / 100)
        color: root.level === 2 ? Theme.danger : root.level === 1 ? Theme.warning : Theme.text
        Behavior on width {
            NumberAnimation {
                duration: Theme.smooth
            }
        }
    }
}
