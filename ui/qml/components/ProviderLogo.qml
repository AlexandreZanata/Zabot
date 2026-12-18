import QtQuick
import Zabot

// A marca do provedor de um agente (`Bots.agents[i].logo`), na cor da marca ou na do texto.
Item {
    id: root
    property string agent: ""
    property int size: 18
    property color fallbackColor: Theme.text
    // Relido quando o catálogo muda.
    readonly property var info: {
        const list = Bots.agents
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === agent)
                return list[i]
        }
        return ({ logo: "agent", logoColor: "" })
    }
    implicitWidth: size
    implicitHeight: size
    Image {
        anchors.centerIn: parent
        width: root.size
        height: root.size
        sourceSize: Qt.size(Math.ceil(root.size * Math.max(1, Screen.devicePixelRatio)), Math.ceil(root.size * Math.max(1, Screen.devicePixelRatio)))
        source: Theme.icon("logo-" + (root.info.logo || "agent"),
                           root.info.logoColor ? root.info.logoColor : root.fallbackColor)
        fillMode: Image.PreserveAspectFit
        smooth: true
    }
}
