import QtQuick
import QtQuick.Layouts
import Zabot

// Pedidos do tópico aberto num cartão só, preso acima do campo de mensagem (DEC-264): as
// aprovações de ferramenta do bot e a pergunta aberta do agente (`ask_user`). O dono nunca rola a
// conversa para achá-los. Com várias, mostra uma por vez ("1 de 3"), aprovações primeiro: elas
// seguram o turno do agente.
//
// Teclado, com o cartão em foco: 1 a 9 escolhem a opção (na aprovação, 1 permite e 2 nega), ↓ e ↑
// andam entre os pedidos, Esc volta ao campo de mensagem. Pedido irreversível só se resolve com o
// clique. Logo depois de a lista mudar, botões e teclas esperam um instante, para um toque não cair
// no pedido que acabou de entrar.
FocusScope {
    id: root
    /// O bot da conversa aberta.
    property string botId: ""
    /// O agente está num turno: a pergunta só se responde depois (como no cartão da conversa).
    property bool busy: false
    /// Esc: o foco volta ao campo de mensagem.
    signal leave

    /// A pergunta aberta do agente: `{messageId, text, options}` ou vazio.
    property var question: ({})
    function readQuestion() {
        root.question = Chat.messages.openQuestion()
    }
    Connections {
        target: Chat.messages
        function onRowsInserted() { root.readQuestion() }
        function onRowsRemoved() { root.readQuestion() }
        function onDataChanged() { root.readQuestion() }
        function onModelReset() { root.readQuestion() }
    }
    Connections {
        target: Chat
        function onStatusChanged() { root.readQuestion() }
        function onTopicChanged() {
            root.readQuestion()
            root.at = 0
            // Abrir um tópico com pedido leva o foco a ele (DEC-264).
            Qt.callLater(() => {
                if (root.count > 0)
                    root.focusCard()
            })
        }
    }
    Component.onCompleted: readQuestion()

    readonly property var approvals: Approvals.pending.filter(a => root.botId !== "" && (a.bot || "") === root.botId
                                                              && ((a.topic || "") === "" || a.topic === Chat.topicId))
    /// Os pedidos na ordem mostrada: `{type: "approval", approval}` ou `{type: "question"}`.
    readonly property var items: {
        const out = root.approvals.map(a => ({ type: "approval", approval: a }))
        if (root.question.messageId)
            out.push({ type: "question" })
        return out
    }
    readonly property int count: items.length
    property int at: 0
    readonly property var current: count > 0 ? items[Math.min(at, count - 1)] : null
    readonly property bool isApproval: current !== null && current.type === "approval"
    readonly property var approval: isApproval ? current.approval : ({})
    readonly property var choices: {
        if (current === null)
            return []
        if (isApproval)
            return [qsTr("Permitir"), qsTr("Negar")]
        return (root.question.options || []).map(o => o.label)
    }
    /// Teclas e botões valem agora.
    readonly property bool canAct: !settling && current !== null
                                   && (isApproval ? !approval.irreversible : !root.busy)
    property bool settling: false

    visible: count > 0
    implicitHeight: visible ? frame.implicitHeight : 0
    onCountChanged: {
        if (at >= count)
            at = Math.max(0, count - 1)
        settling = true
        settle.restart()
        if (count === 0 && card.activeFocus)
            root.leave()
    }

    function focusCard() {
        card.forceActiveFocus()
    }
    function pick(index) {
        if (current === null || settling)
            return
        if (isApproval) {
            if (index === 0)
                Approvals.approve(approval.id)
            else if (index === 1)
                Approvals.deny(approval.id)
            return
        }
        if (!root.busy && index < choices.length)
            Chat.answer(root.question.messageId, index)
    }

    Timer {
        id: settle
        interval: 600
        onTriggered: root.settling = false
    }

    Rectangle {
        id: frame
        anchors.left: parent.left
        anchors.right: parent.right
        implicitHeight: body.implicitHeight + 2 * Theme.pad
        radius: Theme.radius
        color: root.isApproval ? Theme.warningTint : Theme.surface
        border.width: card.activeFocus ? 2 : 1
        border.color: root.isApproval ? Theme.warning : (card.activeFocus ? Theme.accent : Theme.borderStrong)

        Item {
            id: card
            anchors.fill: parent
            focus: true
            activeFocusOnTab: true
            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.current === null ? ""
                             : root.isApproval ? qsTr("Pedido de aprovação: %1").arg(root.approval.title || "")
                                               : qsTr("Pergunta do agente: %1").arg(root.question.text || "")
            Accessible.description: root.isApproval
                                    ? (root.approval.irreversible ? qsTr("Irreversível: use os botões.")
                                                                  : qsTr("1 permite, 2 nega, Esc volta ao campo de mensagem."))
                                    : qsTr("Números escolhem a opção, Esc volta ao campo de mensagem.")
            Keys.onPressed: event => {
                if (event.modifiers !== Qt.NoModifier && event.modifiers !== Qt.KeypadModifier)
                    return
                if (event.key === Qt.Key_Escape) {
                    root.leave()
                    event.accepted = true
                } else if (event.key === Qt.Key_Down || event.key === Qt.Key_J) {
                    if (root.count > 1)
                        root.at = (root.at + 1) % root.count
                    event.accepted = true
                } else if (event.key === Qt.Key_Up || event.key === Qt.Key_K) {
                    if (root.count > 1)
                        root.at = (root.at + root.count - 1) % root.count
                    event.accepted = true
                } else if (event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                    const index = event.key - Qt.Key_1
                    if (root.canAct && index < root.choices.length)
                        root.pick(index)
                    event.accepted = true
                }
            }
            TapHandler {
                onTapped: card.forceActiveFocus()
            }
        }

        ColumnLayout {
            id: body
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.pad
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                Icon {
                    name: root.isApproval ? "shield" : "chat"
                    color: root.isApproval ? Theme.warning : Theme.secondary
                }
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.isApproval ? qsTr("Pedido de aprovação") : qsTr("O agente perguntou")
                    color: Theme.secondary
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    visible: root.count > 1
                    textFormat: Text.PlainText
                    text: qsTr("%1 de %2").arg(Math.min(root.at, root.count - 1) + 1).arg(root.count)
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                }
                IconButton {
                    visible: root.count > 1
                    iconName: "up"
                    iconSize: 14
                    tip: qsTr("Pedido anterior")
                    Accessible.name: tip
                    onClicked: root.at = (root.at + root.count - 1) % root.count
                }
                IconButton {
                    visible: root.count > 1
                    iconName: "chevron-down"
                    iconSize: 14
                    tip: qsTr("Próximo pedido")
                    Accessible.name: tip
                    onClicked: root.at = (root.at + 1) % root.count
                }
            }

            // O título vem da ação (fixo, do zabot) ou é a pergunta do agente; o alvo e o detalhe do
            // agente ficam à parte, nunca como botão (REQ-POL-13).
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.isApproval ? (root.approval.title || "") + (root.approval.irreversible ? qsTr(" (irreversível)") : "")
                                      : (root.question.text || "")
                color: Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                visible: root.isApproval && text !== ""
                textFormat: Text.PlainText
                text: root.approval.target || ""
                color: Theme.muted
                font.family: Theme.mono
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 2
                elide: Text.ElideRight
            }

            Flow {
                Layout.fillWidth: true
                spacing: Theme.gap
                Repeater {
                    model: root.choices
                    delegate: AppButton {
                        required property var modelData
                        required property int index
                        text: (index < 9 ? (index + 1) + "  " : "") + modelData
                        kind: root.isApproval ? (index === 0 ? "primary" : "ghost") : "secondary"
                        enabled: !root.settling && (root.isApproval || !root.busy)
                        Accessible.name: modelData
                        onClicked: root.pick(index)
                    }
                }
                RememberButton {
                    visible: root.isApproval
                    enabled: !root.settling
                    scopes: root.approval.scopes || []
                    title: root.approval.title || ""
                    onChosen: scope => Approvals.approve(root.approval.id, scope)
                }
                AppButton {
                    visible: !root.isApproval
                    text: qsTr("Pular")
                    kind: "ghost"
                    enabled: !root.settling && !root.busy
                    onClicked: Chat.skip(root.question.messageId)
                }
            }
        }
    }
}
