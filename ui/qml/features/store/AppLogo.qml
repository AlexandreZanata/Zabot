import QtQuick
import Zabot

// A marca de um conector num quadro, na cor da marca (`Theme.brand`). Sem marca no manifesto (conector personalizado), mostra o
// ícone genérico de conexão.
Rectangle {
    id: root
    property string icon: ""
    property int size: 44
    readonly property int glyph: Math.round(size * 0.58)

    implicitWidth: size
    implicitHeight: size
    radius: size >= 56 ? Theme.radiusLarge : Theme.radius
    color: Theme.hover
    border.width: 1
    border.color: Theme.border

    Image {
        anchors.centerIn: parent
        width: root.glyph
        height: root.glyph
        sourceSize: Qt.size(Math.ceil(root.glyph * Math.max(1, Screen.devicePixelRatio)), Math.ceil(root.glyph * Math.max(1, Screen.devicePixelRatio)))
        source: root.icon !== "" ? Theme.icon("logo-" + root.icon, Theme.brand(root.icon)) : Theme.icon("plug", Theme.secondary)
    }
}
