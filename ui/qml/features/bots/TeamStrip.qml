import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// "Aguardando respostas" (DEC-96): os pedidos que o agente desta conversa fez a colegas, com a
// situação de cada um. Aparece enquanto algum ainda trabalha; dá para fechar a lista e cancelar um
// pedido.
Rectangle {
    id: root
    /// `[{id, peer, state}]`.
    property var items: []
    property bool expanded: true
    signal cancel(string id)

    readonly property int finished: items.filter(i => i.state !== "working" && i.state !== "queued").length
    readonly property bool waiting: items.some(i => i.state === "working" || i.state === "queued")

    visible: waiting
    implicitHeight: column.implicitHeight + 16
    radius: Theme.radiusLarge
    color: Theme.surface
    border.width: 1
    border.color: Theme.border

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 8
        anchors.leftMargin: 14
        anchors.rightMargin: 10
        spacing: 2

        AbstractButton {
            id: head
            Layout.fillWidth: true
            implicitHeight: 30
            onClicked: root.expanded = !root.expanded
            Accessible.name: qsTr("Aguardando respostas")
            background: null
            contentItem: RowLayout {
                spacing: Theme.gap
                Rectangle {
                    implicitWidth: 16
                    implicitHeight: 16
                    radius: 8
                    color: "transparent"
                    border.width: 1.5
                    border.color: Theme.muted
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Aguardando respostas")
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    text: root.finished + "/" + root.items.length
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
                Icon {
                    name: "chevron-down"
                    size: 14
                    color: Theme.muted
                    rotation: root.expanded ? 0 : -90
                }
            }
        }

        Repeater {
            model: root.expanded ? root.items : []
            RowLayout {
                id: row
                required property var modelData
                readonly property var mate: {
                    Bots.revision
                    return Bots.bot(modelData.peer)
                }
                Layout.fillWidth: true
                implicitHeight: 32
                spacing: Theme.gap
                Avatar {
                    size: 20
                    icon: row.mate.icon || "flabot"
                    color: row.mate.color || ""
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: row.mate.name || "Agente excluído"
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    text: row.modelData.state === "working" ? "Trabalhando"
                        : row.modelData.state === "queued" ? "Solicitada"
                        : row.modelData.state === "done" ? "Respondida"
                        : row.modelData.state === "failed" ? "Falhou" : "Parado"
                    color: row.modelData.state === "failed" ? Theme.danger : Theme.muted
                    font.pixelSize: Theme.fontBody
                }
                TypingDots {
                    visible: row.modelData.state === "working"
                    running: visible
                    dot: 5
                    color: Theme.muted
                }
                Icon {
                    visible: row.modelData.state === "done"
                    name: "check"
                    size: 14
                    color: Theme.success
                }
                IconButton {
                    visible: row.modelData.state === "working" || row.modelData.state === "queued"
                    implicitWidth: 24
                    implicitHeight: 24
                    iconName: "close"
                    iconSize: 13
                    tip: qsTr("Cancelar o pedido")
                    onClicked: root.cancel(row.modelData.id)
                }
            }
        }
    }
}
