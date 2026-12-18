import QtQuick
import QtQuick.Layouts
import Zabot

// Cartão do zabot sobre um app mencionado (DEC-82): conectar, conectar de novo ou permitir que o
// agente use o app. Os textos vêm do serviço; a marca, do catálogo de conectores. Depois da
// escolha, o cartão fica apagado com o que o dono decidiu. `verify_account` (DEC-85) é o mesmo
// cartão para a conta do agente: abre a verificação no navegador e, depois, reenvia a mensagem.
Rectangle {
    id: root
    /// `connect_app`, `reconnect_app`, `allow_app`, `approve_app` ou `verify_account`.
    property string cardKind: ""
    /// ID do conector (do agente, em `verify_account`).
    property string subject: ""
    property string question: ""
    /// `[{label, description}]`: a primeira aceita, a segunda é "Agora não".
    property var options: []
    /// `open`, `answered` ou `skipped`.
    property string status: "open"
    property bool active: true
    signal accepted
    signal declined

    readonly property bool open: status === "open"
    readonly property bool account: cardKind === "verify_account"
    readonly property var app: {
        Connectors.revision
        const all = Connectors.all()
        for (let i = 0; i < all.length; ++i) {
            if (all[i].id === subject)
                return all[i]
        }
        return ({})
    }
    readonly property string outcome: status === "skipped" ? "Agora não"
                                    : cardKind === "allow_app" ? "Permitido"
                                    : cardKind === "approve_app" ? "Aprovado"
                                    : account ? "Conta verificada, mensagem enviada de novo" : "Conectado"

    implicitHeight: body.implicitHeight + 36
    radius: Theme.radiusBubble
    color: Theme.surface
    border.width: 1
    border.color: open ? Theme.borderStrong : Theme.border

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
            AppLogo {
                Layout.alignment: Qt.AlignTop
                visible: !root.account
                icon: root.app.icon || ""
                size: 40
                opacity: root.open ? 1 : 0.6
            }
            Rectangle {
                Layout.alignment: Qt.AlignTop
                visible: root.account
                implicitWidth: 40
                implicitHeight: 40
                radius: Theme.radius
                color: Theme.warningTint
                opacity: root.open ? 1 : 0.6
                Icon {
                    anchors.centerIn: parent
                    name: "shield"
                    color: Theme.warning
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    Layout.fillWidth: true
                    text: root.question
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: root.open ? Theme.text : Theme.muted
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    visible: root.open && root.options.length > 0
                    text: root.options.length > 0 ? root.options[0].description : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                    lineHeight: 1.2
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.open
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                kind: "ghost"
                text: root.options.length > 1 ? root.options[1].label : "Agora não"
                enabled: root.active
                onClicked: root.declined()
            }
            AppButton {
                kind: root.account ? "secondary" : "primary"
                text: root.options.length > 0 ? root.options[0].label : ""
                enabled: root.active
                onClicked: root.accepted()
            }
            AppButton {
                // O link vem dos logs do agente ou da ajuda do provedor (ChatViewModel).
                // `accountRevision` relê quando a leitura dos logs (fora da janela) termina.
                readonly property string link: root.account && root.open && Chat.accountRevision >= 0 ? Chat.accountLink(root.subject) : ""
                visible: link !== ""
                kind: "primary"
                text: qsTr("Verificar conta")
                onClicked: Qt.openUrlExternally(link)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !root.open
            spacing: Theme.gap
            Icon {
                name: root.status === "skipped" ? "minus" : "check"
                size: 14
                color: root.status === "skipped" ? Theme.muted : Theme.success
            }
            Text {
                Layout.fillWidth: true
                text: root.outcome
                textFormat: Text.PlainText
                color: root.status === "skipped" ? Theme.muted : Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
            }
        }
    }
}
