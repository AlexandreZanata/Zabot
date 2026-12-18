import QtQuick
import Zabot

// Copia `payload` para a área de transferência e confirma por um instante.
IconButton {
    id: root
    property string payload
    property bool done: false

    implicitWidth: 28
    implicitHeight: 28
    iconName: done ? "check" : "copy"
    iconSize: 15
    tip: done ? "Copiado" : "Copiar"
    onClicked: {
        Actions.copy(root.payload)
        root.done = true
        reset.restart()
    }
    Timer {
        id: reset
        interval: 1600
        onTriggered: root.done = false
    }
}
