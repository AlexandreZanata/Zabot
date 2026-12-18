import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Campos de um bot: aparência (cor e ícone), nome, função e o modelo que responde. Usado na
// criação e nas configurações; quem usa decide o botão de gravar.
ColumnLayout {
    id: root
    property bool compact: false
    property string botId: ""
    property alias name: nameField.text
    property alias instruction: instructionField.text
    property string color: Theme.defaultBotColor
    property string icon: "flabot"
    property string agent: ""
    property string model: ""
    property string effort: ""
    // O dono escolheu uma cor: trocar de ícone não a muda mais.
    property bool colorChosen: false

    readonly property var agentInfo: {
        const list = Bots.agents
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === agent)
                return list[i]
        }
        return null
    }
    readonly property bool usable: name.trim() !== "" && agentInfo !== null && agentInfo.installed && agentInfo.trusted

    function defaultAgent() {
        const preferred = Bots.defaultChoice.agent
        if (preferred !== "")
            return preferred
        const list = Bots.agents
        let pick = ""
        for (let i = 0; i < list.length; ++i) {
            if (!list[i].installed)
                continue
            if (list[i].trusted)
                return list[i].id
            if (pick === "")
                pick = list[i].id
        }
        return pick !== "" ? pick : (list.length > 0 ? list[0].id : "")
    }

    function reset() {
        botId = ""
        name = "Novo agente"
        instruction = ""
        icon = "flabot"
        color = Avatars.nativeColor(icon)
        colorChosen = false
        const choice = Bots.defaultChoice
        agent = defaultAgent()
        model = choice.agent === agent ? choice.model : ""
        effort = choice.agent === agent ? choice.effort : ""
    }

    function load(bot) {
        botId = bot.botId || ""
        name = bot.name || ""
        instruction = bot.instruction || ""
        icon = bot.icon || "flabot"
        color = bot.color || Avatars.nativeColor(icon)
        colorChosen = true
        agent = bot.agent || defaultAgent()
        model = bot.model || ""
        effort = bot.effort || ""
    }

    function values() {
        return {
            id: botId,
            name: name,
            instruction: instruction,
            color: color,
            icon: icon,
            agent: agent,
            model: model,
            effort: effort
        }
    }

    function focusName() {
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    spacing: 0

    Avatar {
        Layout.alignment: Qt.AlignHCenter
        size: root.compact ? 64 : 80
        icon: root.icon
        color: root.color
        blinking: true
    }

    ColorPicker {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 28
        value: root.color
        swatch: root.compact ? 16 : 20
        columnSpacing: root.compact ? 12 : 20
        rowSpacing: root.compact ? 12 : 20
        onPicked: color => {
            root.color = color
            root.colorChosen = true
        }
    }

    IconPicker {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: 22
        value: root.icon
        color: root.color
        onPicked: icon => {
            root.icon = icon
            if (!root.colorChosen)
                root.color = Avatars.nativeColor(icon)
        }
    }

    Row {
        Layout.topMargin: 24
        spacing: 4
        Text {
            textFormat: Text.PlainText
            text: qsTr("Nome")
            color: Theme.text
            font.pixelSize: Theme.fontChat
            font.weight: Font.Medium
        }
        Text {
            textFormat: Text.PlainText
            text: "*"
            color: Theme.danger
            font.pixelSize: Theme.fontChat
        }
    }
    AppTextField {
        id: nameField
        Layout.fillWidth: true
        Layout.topMargin: 8
        maximumLength: 60
    }

    Text {
        textFormat: Text.PlainText
        Layout.topMargin: 20
        text: qsTr("Em que este agente deve ajudar?")
        color: Theme.text
        font.pixelSize: Theme.fontChat
        font.weight: Font.Medium
    }
    AppTextArea {
        id: instructionField
        Layout.fillWidth: true
        Layout.topMargin: 8
        placeholder: qsTr("Planejar viagens, comparar opções ou ajudar no trabalho diário.")
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 16
        implicitHeight: 54
        radius: Theme.radius
        color: "transparent"
        border.width: 1
        border.color: Theme.borderStrong

        Text {
            textFormat: Text.PlainText
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Modelo")
            color: Theme.text
            font.pixelSize: Theme.fontChat
            font.weight: Font.Medium
        }
        ModelButton {
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            above: true
            agent: root.agent
            model: root.model
            effort: root.effort
            onPicked: (agent, model, effort) => {
                root.agent = agent
                root.model = model
                root.effort = effort
            }
        }
    }

    // Um agente novo precisa da confiança do dono antes de rodar neste computador.
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 10
        visible: root.agentInfo !== null && (!root.agentInfo.installed || !root.agentInfo.trusted)
        spacing: Theme.gap
        Icon {
            name: "shield"
            size: 16
            color: Theme.warning
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: root.agentInfo === null ? ""
                : !root.agentInfo.installed ? "O programa do " + root.agentInfo.name + " não foi encontrado neste computador."
                : "O zabot vai executar o " + root.agentInfo.name + " neste computador. Confirme que você confia nele."
        }
        AppButton {
            visible: root.agentInfo !== null && root.agentInfo.installed && !root.agentInfo.trusted
            text: qsTr("Confiar")
            implicitHeight: 32
            onClicked: Bots.trust(root.agent)
        }
    }
}
