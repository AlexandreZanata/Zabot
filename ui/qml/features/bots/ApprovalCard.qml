import QtQuick
import QtQuick.Layouts
import Zabot

// Pedido de aprovação da conversa, como cartão no fim do chat (DEC-84), no lugar da faixa do topo.
// O título vem da ação (fixo, do zabot); o alvo e o texto do agente ficam à parte, nunca como
// título nem botão (REQ-POL-13).
Rectangle {
    id: root
    /// `{id, title, target, detail, irreversible}` de `Approvals.pending`.
    property var approval: ({})
    signal approved
    /// Aprovou e pediu para lembrar no escopo `scope` (DEC-166).
    signal remembered(string scope)
    signal denied
    property bool expanded: false

    Accessible.role: Accessible.AlertMessage
    Accessible.name: "Pedido de aprovação" + (root.approval.topicTitle ? " do tópico " + root.approval.topicTitle : "")
                     + ": " + (root.approval.title || "") + (root.approval.irreversible ? ", irreversível" : "")

    implicitHeight: body.implicitHeight + 36
    radius: Theme.radiusBubble
    color: Theme.surface
    border.width: 1
    border.color: Theme.warning

    ColumnLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 20
        anchors.topMargin: 18
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.pad
            Rectangle {
                Layout.alignment: Qt.AlignTop
                implicitWidth: 40
                implicitHeight: 40
                radius: Theme.radius
                color: Theme.warningTint
                Icon {
                    anchors.centerIn: parent
                    name: "shield"
                    color: Theme.warning
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                // De que tópico é o pedido, quando não é o que está aberto (DEC-132).
                Text {
                    Layout.fillWidth: true
                    visible: (root.approval.topic || "") !== "" && root.approval.topic !== Chat.topicId
                    text: "No tópico " + (root.approval.topicTitle || "")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.secondary
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    text: (root.approval.title || "") + (root.approval.irreversible ? " (irreversível)" : "")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: root.approval.target || ""
                    textFormat: Text.PlainText
                    color: Theme.muted
                    font.family: Theme.mono
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: root.expanded ? 1000 : 6
                    elide: Text.ElideRight
                }
                Text {
                    id: detailText
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: root.approval.detail || ""
                    textFormat: Text.PlainText
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                    maximumLineCount: root.expanded ? 1000 : 4
                    elide: Text.ElideRight
                }
                // O texto inteiro do agente fica a um clique (auditoria 3.6 item 3).
                Text {
                    visible: root.expanded || detailText.truncated || (root.approval.target || "").length > 360
                    // Nunca cortar em silêncio (auditoria seção 5): o tamanho do alvo aparece antes de abrir.
                    text: root.expanded ? qsTr("Mostrar menos")
                                        : qsTr("Mostrar detalhes (alvo com %1 caracteres)").arg((root.approval.target || "").length)
                    textFormat: Text.PlainText
                    color: Theme.secondary
                    font.pixelSize: Theme.fontSmall
                    font.underline: true
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    TapHandler {
                        onTapped: root.expanded = !root.expanded
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            RememberButton {
                scopes: root.approval.scopes || []
                title: root.approval.title || ""
                onChosen: scope => root.remembered(scope)
            }
            AppButton {
                kind: "ghost"
                text: qsTr("Negar")
                Accessible.name: "Negar: " + (root.approval.title || "")
                onClicked: root.denied()
            }
            AppButton {
                kind: "primary"
                text: qsTr("Aprovar")
                Accessible.name: "Aprovar: " + (root.approval.title || "")
                onClicked: root.approved()
            }
        }
    }
}
