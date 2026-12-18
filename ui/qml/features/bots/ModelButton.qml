import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "Labels.js" as Labels

// "Modelo · Esforço": mostra a escolha do bot e abre o seletor de agente, modelo e esforço.
AbstractButton {
    id: root
    property string agent: ""
    property string model: ""
    property string effort: ""
    // O seletor abre para baixo (barra do topo) ou para cima (formulário).
    property bool above: false
    signal picked(string agent, string model, string effort)

    // Relê as opções quando o serviço avisa que mudaram.
    property int rev: 0
    readonly property var options: {
        rev
        return Bots.agentOptions(agent)
    }
    readonly property string modelName: {
        const id = model !== "" ? model : options.model
        const name = Labels.nameOf(options.models, id)
        if (name !== "")
            return name
        if (options.probing)
            return "Lendo modelos…"
        return agentName
    }
    readonly property string effortName: {
        const id = effort !== "" ? effort : options.effort
        if (id === "" || options.efforts.length === 0)
            return ""
        return Labels.effort(id, Labels.nameOf(options.efforts, id))
    }
    readonly property string agentName: {
        const list = Bots.agents
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === agent)
                return list[i].name
        }
        return agent === "" ? "Escolher agente" : agent
    }

    Connections {
        target: Bots
        function onAgentOptionsChanged() {
            root.rev++
        }
    }

    hoverEnabled: true
    implicitHeight: 34
    leftPadding: 12
    rightPadding: 10
    onClicked: picker.opened ? picker.close() : picker.open()

    background: Rectangle {
        radius: Theme.radius
        color: root.down || picker.opened ? Theme.hover : root.hovered ? Theme.raised : "transparent"
    }
    contentItem: RowLayout {
        spacing: 8
        ProviderLogo {
            agent: root.agent
            size: 16
        }
        Text {
            textFormat: Text.PlainText
            text: root.modelName
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            Layout.maximumWidth: 260
        }
        Text {
            textFormat: Text.PlainText
            visible: root.effortName !== ""
            text: "·  " + root.effortName
            color: Theme.muted
            font.pixelSize: Theme.fontTitle
        }
        Icon {
            name: "chevron-down"
            size: 14
            color: Theme.muted
            rotation: picker.opened ? 180 : 0
        }
    }

    ModelPicker {
        id: picker
        x: root.width - width
        above: root.above
        agent: root.agent
        model: root.model
        effort: root.effort
        onPicked: (agent, model, effort) => root.picked(agent, model, effort)
    }
}
