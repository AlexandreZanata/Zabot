import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Pedidos de aprovação que não estão à vista na conversa aberta (os da conversa aberta viram
// cartão no chat, `ApprovalCard`): os sem bot e os de outros bots (DEC-132). Cada linha diz de quem
// é o pedido (bot e tópico, ou a rodada) antes do que ele pede. O título vem da ação (fixo); o
// texto do agente fica à parte e abre por inteiro em "Mostrar detalhes".
//
// As linhas ficam paradas: o modelo é sincronizado por id (uma linha que sai não troca as outras
// de lugar) e, logo depois de a lista mudar, os botões esperam um instante, para um clique não
// cair no pedido que deslizou para baixo do ponteiro. Teclado: com uma linha em foco, A aprova,
// D nega, J e K andam entre as linhas; pedido irreversível só se resolve com o clique.
ColumnLayout {
    id: root
    /// O bot da conversa aberta: os pedidos dele já aparecem como cartão.
    property string openBot: ""
    /// Abrir a conversa dona do pedido.
    signal openOwner(string bot, string topic)

    readonly property var shown: Approvals.pending.filter(a => (a.bot || "") === "" || a.bot !== root.openBot)
    property bool settling: false
    spacing: Theme.gap
    visible: rows.count > 0

    function sync() {
        const next = root.shown
        const ids = next.map(a => a.id)
        let changed = false
        for (let i = rows.count - 1; i >= 0; --i) {
            if (ids.indexOf(rows.get(i).approvalId) < 0) {
                rows.remove(i)
                changed = true
            }
        }
        for (const a of next) {
            let at = -1
            for (let i = 0; i < rows.count; ++i) {
                if (rows.get(i).approvalId === a.id) {
                    at = i
                    break
                }
            }
            const owner = a.bot === "" ? "Rodada " + String(a.run).slice(0, 8)
                                       : (Bots.bot(a.bot).name || a.bot) + (a.topicTitle ? " · " + a.topicTitle : "")
            const row = {
                approvalId: a.id, bot: a.bot || "", topic: a.topic || "", owner: owner, title: a.title,
                target: a.target, detail: a.detail || "", irreversible: a.irreversible,
                // Lista de objetos não cabe numa linha de ListModel: vai como texto.
                scopes: JSON.stringify(a.scopes || [])
            }
            if (at < 0) {
                rows.append(row)
                changed = true
            } else {
                rows.set(at, row)
            }
        }
        if (changed) {
            root.settling = true
            settle.restart()
        }
    }
    onShownChanged: sync()
    Component.onCompleted: sync()

    Timer {
        id: settle
        interval: 600
        onTriggered: root.settling = false
    }
    ListModel {
        id: rows
    }

    Repeater {
        id: repeater
        model: rows
        delegate: Rectangle {
            id: item
            required property int index
            required property string approvalId
            required property string bot
            required property string topic
            required property string owner
            required property string title
            required property string target
            required property string detail
            required property bool irreversible
            required property string scopes
            property bool expanded: false
            Layout.fillWidth: true
            implicitHeight: body.implicitHeight + 2 * Theme.pad
            radius: Theme.radius
            color: Theme.warningTint
            border.width: activeFocus ? 2 : 1
            border.color: Theme.warning
            activeFocusOnTab: true
            Accessible.role: Accessible.AlertMessage
            Accessible.name: "Pedido de aprovação de " + item.owner + ": " + item.title
                             + (item.irreversible ? ", irreversível" : "") + ". Alvo: " + item.target
            Accessible.description: item.irreversible ? "Use os botões para responder."
                                                      : "A aprova, D nega."

            function step(delta) {
                const next = repeater.itemAt(item.index + delta)
                if (next)
                    next.forceActiveFocus()
            }
            Keys.onPressed: event => {
                if (event.modifiers !== Qt.NoModifier)
                    return
                if (event.key === Qt.Key_J || event.key === Qt.Key_Down) {
                    item.step(1)
                    event.accepted = true
                } else if (event.key === Qt.Key_K || event.key === Qt.Key_Up) {
                    item.step(-1)
                    event.accepted = true
                } else if (!item.irreversible && !root.settling && event.key === Qt.Key_A) {
                    Approvals.approve(item.approvalId)
                    event.accepted = true
                } else if (!item.irreversible && !root.settling && event.key === Qt.Key_D) {
                    Approvals.deny(item.approvalId)
                    event.accepted = true
                }
            }
            TapHandler {
                onTapped: item.forceActiveFocus()
            }

            RowLayout {
                id: body
                anchors.fill: parent
                anchors.margins: Theme.pad
                spacing: Theme.pad
                Icon {
                    Layout.alignment: Qt.AlignTop
                    name: "shield"
                    color: Theme.warning
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: item.owner
                        color: Theme.secondary
                        font.pixelSize: Theme.fontSmall
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: item.title + (item.irreversible ? " (irreversível)" : "")
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    Text {
                        Layout.fillWidth: true
                        text: item.target
                        textFormat: Text.PlainText
                        color: Theme.muted
                        font.family: Theme.mono
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: item.expanded ? 1000 : 4
                        elide: Text.ElideRight
                    }
                    Text {
                        id: detailText
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: item.detail
                        textFormat: Text.PlainText
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                        maximumLineCount: item.expanded ? 1000 : 3
                        elide: Text.ElideRight
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: item.expanded || detailText.truncated || item.target.length > 240
                        text: item.expanded ? qsTr("Mostrar menos")
                                             : qsTr("Mostrar detalhes (alvo com %1 caracteres)").arg(item.target.length)
                        color: Theme.secondary
                        font.pixelSize: Theme.fontSmall
                        font.underline: true
                        Accessible.role: Accessible.Button
                        Accessible.name: text
                        TapHandler {
                            onTapped: item.expanded = !item.expanded
                        }
                    }
                }
                AppButton {
                    visible: item.bot !== ""
                    text: qsTr("Abrir")
                    kind: "ghost"
                    Accessible.name: "Abrir a conversa de " + item.owner
                    onClicked: root.openOwner(item.bot, item.topic)
                }
                RememberButton {
                    enabled: !root.settling
                    scopes: JSON.parse(item.scopes)
                    title: item.title
                    onChosen: scope => Approvals.approve(item.approvalId, scope)
                }
                AppButton {
                    text: qsTr("Negar")
                    kind: "ghost"
                    enabled: !root.settling
                    Accessible.name: "Negar: " + item.title
                    onClicked: Approvals.deny(item.approvalId)
                }
                AppButton {
                    text: qsTr("Aprovar")
                    kind: "primary"
                    enabled: !root.settling
                    Accessible.name: "Aprovar: " + item.title
                    onClicked: Approvals.approve(item.approvalId)
                }
            }
        }
    }
}
