import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Modelos de reserva: para onde a conversa vai quando o modelo principal bate no limite ou cai; e
// a conferência de fim de turno (DEC-243).
Item {
    id: root
    property string title: "Modelos de reserva"
    property string botId: ""
    readonly property var bot: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property var order: bot.fallback || []
    readonly property int limit: 5

    function store(next) {
        Bots.patch(botId, { fallback: next })
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.gap

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Se o modelo principal atingir o limite de uso ou ficar fora do ar, o agente continua no próximo da lista, com o resumo da conversa, as instruções e as memórias. Pode ser de outro provedor.")
        }
        Repeater {
            model: root.order
            Rectangle {
                id: item
                required property var modelData
                required property int index
                Layout.fillWidth: true
                implicitHeight: 52
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                Text {
                    textFormat: Text.PlainText
                    anchors.left: parent.left
                    anchors.leftMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: (item.index + 1) + "º"
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
                ModelButton {
                    anchors.left: parent.left
                    anchors.leftMargin: 40
                    anchors.right: remove.left
                    anchors.verticalCenter: parent.verticalCenter
                    agent: item.modelData.agent
                    model: item.modelData.model
                    effort: item.modelData.effort
                    onPicked: (agent, model, effort) => {
                        const next = root.order.slice()
                        next[item.index] = { agent: agent, model: model, effort: effort }
                        root.store(next)
                    }
                }
                IconButton {
                    id: remove
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "close"
                    iconSize: 16
                    tip: qsTr("Tirar da lista")
                    onClicked: {
                        const next = root.order.slice()
                        next.splice(item.index, 1)
                        root.store(next)
                    }
                }
            }
        }
        AppButton {
            Layout.fillWidth: true
            visible: root.order.length < root.limit
            text: root.order.length === 0 ? "Adicionar modelo de reserva" : "Adicionar outro"
            iconName: "plus"
            onClicked: {
                const next = root.order.slice()
                next.push({ agent: root.bot.agent, model: "", effort: "" })
                root.store(next)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.pad
            visible: root.order.length > 0
            spacing: Theme.gap
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Perguntar antes de trocar")
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.Medium
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    text: root.bot.fallbackAsk ? "O agente mostra um cartão e espera você escolher." : "O agente troca sozinho e avisa na conversa."
                }
            }
            Switch {
                checked: root.bot.fallbackAsk === true
                onToggled: Bots.patch(root.botId, { fallbackAsk: checked })
            }
        }
        // DEC-243: a conferência de fim de turno, ligada por padrão.
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.pad
            spacing: Theme.gap
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Conferir se o pedido terminou")
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.Medium
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    text: root.bot.finishCheck !== false
                          ? qsTr("Quando o agente para no meio, ele continua sozinho (até duas vezes) ou mostra um cartão para você decidir.")
                          : qsTr("O agente para quando acha que terminou, sem conferência.")
                }
            }
            Switch {
                checked: root.bot.finishCheck !== false
                onToggled: Bots.patch(root.botId, { finishCheck: checked })
            }
        }
        Item {
            Layout.fillHeight: true
        }
    }
}