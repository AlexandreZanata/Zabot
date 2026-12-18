import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Vincular um chat do Telegram ao bot da pessoa (DEC-241): o zabot gera um código de uso único e
// abre `t.me/<bot>?start=` (conversa direta) ou `?startgroup=` (grupo). Quando o bot recebe o
// código, o canal avisa (`chatLinked`) e o diálogo que usa este painel segue sozinho. O link
// nunca fica guardado aqui: cada toque pede um código novo e o entrega direto ao navegador.
ColumnLayout {
    id: root
    /// O canal (`Telegram`).
    property var channel: Telegram
    /// A conta (bot) que recebe o vínculo.
    property string number: ""
    /// Algum link já foi aberto: a tela mostra que espera o Telegram.
    property bool opened: false
    property string error: ""
    /// "Agora não" (ou "Pular").
    signal skipped()

    function reset() {
        opened = false
        error = ""
    }
    function openLink(group) {
        error = ""
        const url = root.channel.chatLinkUrl(root.number, group)
        if (url === "")
            return
        opened = true
        Qt.openUrlExternally(url)
    }

    spacing: Theme.pad

    Connections {
        target: root.channel
        enabled: root.visible
        function onFailed(message) {
            root.error = message
        }
    }

    component Step: RowLayout {
        id: step
        property int number: 1
        property string text
        Layout.fillWidth: true
        spacing: Theme.gap
        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 22
            implicitHeight: 22
            radius: 11
            color: Theme.hover
            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                text: step.number
                color: Theme.text
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: step.text
            color: Theme.secondary
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
            lineHeight: 1.2
        }
    }

    Step {
        number: 1
        text: qsTr("O Telegram abre no navegador")
    }
    Step {
        number: 2
        text: qsTr("Escolha o grupo ou toque em Começar na conversa direta")
    }
    Step {
        number: 3
        text: qsTr("Esta janela continua sozinha quando o chat for vinculado")
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: Theme.gap
        AppButton {
            kind: "primary"
            iconName: "chat"
            text: qsTr("Abrir um chat direto")
            enabled: root.number !== ""
            onClicked: root.openLink(false)
        }
        AppButton {
            iconName: "plus"
            text: qsTr("Adicionar a um grupo")
            enabled: root.number !== ""
            onClicked: root.openLink(true)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.gap
        TypingDots {
            visible: root.opened && root.error === ""
            running: visible
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.error !== "" ? root.error
                  : root.opened ? qsTr("Aguardando o Telegram. O link vale 15 minutos e serve uma vez só.")
                  : qsTr("Só os chats vinculados (ou aprovados em Solicitações) falam com os seus agentes.")
            color: root.error !== "" ? Theme.danger : Theme.muted
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Item {
            Layout.fillWidth: true
        }
        AppButton {
            kind: "ghost"
            text: qsTr("Agora não")
            onClicked: root.skipped()
        }
    }
}
