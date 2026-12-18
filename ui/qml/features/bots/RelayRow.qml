import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Uma linha da conversa entre agentes (DEC-96), discreta e centrada, que abre o texto ao clicar:
// "2 mensagens com [avatares] 2 agentes", "Mensagem de X", "Informou X" ou "Atualização de X".
Column {
    id: root
    /// `asked`, `received`, `reported` ou `updated`.
    property string relay
    /// O outro bot (nas linhas com um só).
    property string peer
    property string text
    property var blocks: []
    property string time
    property string requestState: "working"
    /// Pedidos da linha `asked`: `[{peer, text, state, blocks}]`.
    property var group: []
    /// A resposta de um colega e o pedido recebido são conversa: chegam abertos, como balão.
    /// Só o resumo dos pedidos enviados e o "Informou" começam fechados.
    property bool open: root.relay === "updated" || root.relay === "received"

    readonly property var peers: {
        Bots.revision
        const ids = root.relay === "asked" ? root.group.map(g => g.peer) : [root.peer]
        const unique = ids.filter((id, i) => ids.indexOf(id) === i)
        return unique.map(id => {
            const b = Bots.bot(id)
            return { id: id, name: b.name || "Agente excluído", icon: b.icon || "flabot", color: b.color || "" }
        })
    }
    readonly property string lead: {
        if (root.relay === "asked")
            return root.group.length === 1 ? "Mensagem enviada a" : root.group.length + " mensagens com"
        if (root.relay === "received")
            return "Mensagem de"
        if (root.relay === "reported")
            return "Informou"
        return root.requestState === "failed" ? "Falha de"
             : root.requestState === "cancelled" ? "Cancelado:" : "Atualização de"
    }
    readonly property string who: root.peers.length === 1 ? root.peers[0].name : root.peers.length + " agentes"

    spacing: 8

    AbstractButton {
        id: head
        anchors.horizontalCenter: parent.horizontalCenter
        implicitWidth: line.implicitWidth + 16
        implicitHeight: 26
        hoverEnabled: true
        Accessible.name: root.lead + " " + root.who
        onClicked: root.open = !root.open
        background: Rectangle {
            radius: height / 2
            color: head.hovered ? Theme.hover : "transparent"
        }
        contentItem: RowLayout {
            id: line
            spacing: 6
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 8
                text: root.lead
                color: Theme.muted
                font.pixelSize: Theme.fontBody
            }
            Row {
                spacing: -6
                Repeater {
                    model: root.peers.slice(0, 4)
                    Avatar {
                        required property var modelData
                        size: 18
                        icon: modelData.icon
                        color: modelData.color
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                text: root.who
                color: Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
            }
            Text {
                textFormat: Text.PlainText
                text: root.time
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
            Icon {
                Layout.rightMargin: 6
                name: "chevron-down"
                size: 14
                color: Theme.faint
                rotation: root.open ? 180 : 0
            }
        }
    }

    // O texto, aberto: um bloco por pedido (na linha `asked`) ou o texto da linha.
    Repeater {
        model: root.open ? (root.relay === "asked" ? root.group : [{ peer: root.peer, text: root.text, state: root.requestState, blocks: root.blocks }]) : []
        Rectangle {
            id: item
            required property var modelData
            readonly property var mate: {
                Bots.revision
                return Bots.bot(modelData.peer)
            }
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(760, root.width)
            height: content.implicitHeight + 24
            radius: Theme.radiusLarge
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            ColumnLayout {
                id: content
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 6
                RowLayout {
                    visible: root.relay === "asked"
                    spacing: 6
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Para")
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                    Avatar {
                        size: 16
                        icon: item.mate.icon || "flabot"
                        color: item.mate.color || ""
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: item.mate.name || "Agente excluído"
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: item.modelData.state === "working" ? "· trabalhando"
                            : item.modelData.state === "done" ? "· respondeu"
                            : item.modelData.state === "failed" ? "· falhou" : "· cancelado"
                        color: item.modelData.state === "failed" ? Theme.danger : Theme.faint
                        font.pixelSize: Theme.fontSmall
                    }
                }
                MarkdownView {
                    Layout.fillWidth: true
                    blocks: item.modelData.blocks || []
                    baseDir: Bots.workdirPath(Chat.botId)
                    onLinkActivated: link => Actions.askOpen(link)
                }
            }
        }
    }
}
