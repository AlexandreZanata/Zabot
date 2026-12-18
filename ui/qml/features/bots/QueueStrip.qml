import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Fila de envio (DEC-170, revisa a DEC-88): as mensagens que esperam o agente terminar, em ordem,
// guardadas pelo serviço e vivas depois de reiniciar. Cada uma pode voltar ao campo para editar,
// subir uma posição ou sair da fila. A fila pode ser pausada; parada, mostra o motivo e "Retomar".
// Com o agente aceitando, "Guiar agora" leva o item para dentro do turno em andamento (DEC-250).
ColumnLayout {
    id: root
    /// `[{id, text}]`, na ordem de saída.
    property var items: []
    property bool paused: false
    /// Por que a fila parou; vazio se foi o dono que pausou.
    property string reason: ""
    /// O agente está respondendo.
    property bool busy: false
    /// "Guiar agora" vale para os itens sem menções (DEC-250); falso, a fila fica como sempre.
    property bool steerable: false
    /// Uma mensagem está indo para dentro do turno.
    property bool steering: false
    signal remove(string id)
    signal steer(string id)
    signal edit(string id)
    signal moveUp(string id, int position)
    signal pause
    signal resume

    visible: items.length > 0
    spacing: 4

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.gap
        Icon {
            name: "clock"
            size: 14
            color: root.paused ? Theme.warning : Theme.muted
        }
        Text {
            id: summary
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.paused ? (root.reason !== "" ? root.reason : qsTr("Fila pausada: retome para enviar"))
                : !root.busy ? qsTr("Enviando…")
                : root.items.length === 1 ? qsTr("1 mensagem na fila: sai quando o agente terminar")
                : qsTr("%1 mensagens na fila: saem juntas quando o agente terminar").arg(root.items.length)
            color: root.paused ? Theme.warning : Theme.muted
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
            ToolTip.visible: summaryHover.hovered && summary.truncated
            ToolTip.text: summary.text
            HoverHandler {
                id: summaryHover
            }
        }
        AppButton {
            text: root.paused ? qsTr("Retomar") : qsTr("Pausar")
            kind: "ghost"
            onClicked: root.paused ? root.resume() : root.pause()
        }
    }

    Repeater {
        model: root.items
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            Layout.fillWidth: true
            implicitHeight: 34
            radius: Theme.radiusSmall
            color: Theme.surface
            border.width: 1
            border.color: Theme.border

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 4
                spacing: 6
                Text {
                    textFormat: Text.PlainText
                    text: (row.index + 1) + "."
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    Layout.fillWidth: true
                    text: row.modelData.text.replace(/\s+/g, " ")
                    textFormat: Text.PlainText
                    color: Theme.secondary
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }
                AppButton {
                    visible: root.steerable && (!row.modelData.mentions || row.modelData.mentions.length === 0)
                    enabled: !root.steering
                    kind: "ghost"
                    implicitHeight: 26
                    leftPadding: 10
                    rightPadding: 10
                    font.pixelSize: Theme.fontSmall
                    text: root.steering ? qsTr("Guiando…") : qsTr("Guiar agora")
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Manda já, sem parar o que o agente está fazendo")
                    Accessible.name: qsTr("Guiar agora: manda esta mensagem para o turno em andamento")
                    onClicked: root.steer(row.modelData.id)
                }
                IconButton {
                    visible: row.index > 0
                    implicitWidth: 26
                    implicitHeight: 26
                    iconSize: 14
                    iconName: "up"
                    tip: qsTr("Subir na fila")
                    onClicked: root.moveUp(row.modelData.id, row.index - 1)
                }
                IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    iconSize: 14
                    iconName: "edit"
                    tip: qsTr("Editar (volta para o campo)")
                    onClicked: root.edit(row.modelData.id)
                }
                IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    iconSize: 14
                    iconName: "close"
                    tip: qsTr("Tirar da fila")
                    onClicked: root.remove(row.modelData.id)
                }
            }
        }
    }
}
