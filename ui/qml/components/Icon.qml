import QtQuick
import Zabot

// Ícone de traço embutido (resources/icons), na cor pedida.
Item {
    id: root
    property string name
    property color color: Theme.text
    property int size: 18

    readonly property real density: Math.max(1, Screen.devicePixelRatio)
    implicitWidth: size
    implicitHeight: size

    Image {
        anchors.centerIn: parent
        width: root.size
        height: root.size
        // Na densidade da tela em que o ícone está (auditoria 8 item 28): nem borrado a 3×, nem
        // pixels sobrando a 1×.
        sourceSize: Qt.size(Math.ceil(root.size * root.density), Math.ceil(root.size * root.density))
        source: root.name === "" ? "" : Theme.icon(root.name, root.color)
        fillMode: Image.PreserveAspectFit
        smooth: true
    }
}
