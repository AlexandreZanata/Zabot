import QtQuick
import Zabot

// Avatar de bot: corpo na cor do bot e olhos numa camada própria, que pisca de vez em quando.
// `color` vazio mostra as cores originais do ícone.
Item {
    id: root
    property string icon: "flabot"
    property string color: ""
    property int size: 40
    property bool blinking: false

    implicitWidth: size
    implicitHeight: size

    readonly property string tint: color === "" ? "native" : Theme.hex(color)
    readonly property string base: "image://avatar/" + icon + "/" + tint
    readonly property rect eyes: Avatars.eyes(icon)
    // Os provedores desenham na densidade da tela em que o avatar está (auditoria 8 item 28).
    readonly property real density: Math.max(1, Screen.devicePixelRatio)
    readonly property size pixels: Qt.size(Math.ceil(size * density), Math.ceil(size * density))

    Image {
        anchors.fill: parent
        source: root.base + "/body"
        sourceSize: root.pixels
        asynchronous: true
        smooth: true
    }
    Image {
        anchors.fill: parent
        source: root.base + "/eyes"
        sourceSize: root.pixels
        asynchronous: true
        smooth: true
        transform: Scale {
            id: lid
            origin.x: root.width * (root.eyes.x + root.eyes.width / 2)
            origin.y: root.height * (root.eyes.y + root.eyes.height / 2)
            yScale: 1
        }
    }

    // Só o avatar em destaque pisca: uma animação por linha da lista manteria a tela redesenhando.
    SequentialAnimation {
        running: root.blinking && root.visible && !Theme.calm && !Theme.still
        loops: Animation.Infinite
        onRunningChanged: if (!running) lid.yScale = 1
        PauseAnimation {
            duration: 2400 + Math.floor(Math.random() * 2800)
        }
        NumberAnimation {
            target: lid
            property: "yScale"
            to: 0.14
            duration: 75
            easing.type: Easing.InQuad
        }
        NumberAnimation {
            target: lid
            property: "yScale"
            to: 1
            duration: 110
            easing.type: Easing.OutQuad
        }
    }
}
