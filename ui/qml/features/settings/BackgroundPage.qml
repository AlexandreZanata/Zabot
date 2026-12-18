import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Segundo plano: o zabot continua trabalhando com a janela fechada e pode subir com o sistema.
Flickable {
    id: root
    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    readonly property var routines: {
        Routines.revision
        return Routines.all().filter(r => r.enabled && r.schedule.type !== "manual")
    }

    component Option: Rectangle {
        id: option
        property string heading
        property string detail
        property bool checked: false
        property bool available: true
        signal toggled(bool on)
        Layout.fillWidth: true
        implicitHeight: Math.max(72, text.implicitHeight + 28)
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            spacing: Theme.pad
            ColumnLayout {
                id: text
                Layout.fillWidth: true
                spacing: 3
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: option.heading
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: option.detail
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                    wrapMode: Text.Wrap
                }
            }
            Switch {
                enabled: option.available
                checked: option.checked
                Accessible.name: option.heading
                onToggled: option.toggled(checked)
            }
        }
    }

    ColumnLayout {
        id: column
        x: Math.max(32, (root.width - width) / 2)
        y: 32
        width: Math.min(820, root.width - 64)
        spacing: Theme.pad

        PageHeader {
            Layout.fillWidth: true
            heading: qsTr("Segundo plano")
            subtitle: qsTr("Rotinas e conversas em andamento continuam com a janela fechada. Nada disso vem ligado: você decide.")
        }

        Option {
            Layout.topMargin: Theme.pad
            heading: qsTr("Continuar rodando ao fechar a janela")
            detail: qsTr("Fechar a janela só a esconde. Abrir o zabot de novo mostra tudo como estava, sem reiniciar nada. Para encerrar de verdade, use “Sair do zabot”.")
            checked: Background.keepRunning
            onToggled: on => Background.keepRunning = on
        }
        Option {
            heading: qsTr("Abrir junto com o computador")
            detail: Background.autostartSupported
                ? "O zabot sobe sem janela quando você entra na sua sessão, e as rotinas rodam na hora marcada mesmo sem você abrir nada."
                : "Este sistema não tem início automático pelo zabot."
            available: Background.autostartSupported
            checked: Background.autostart
            onToggled: on => Background.autostart = on
        }
        SectionLabel {
            Layout.topMargin: Theme.pad
            text: qsTr("Velocidade")
        }
        Option {
            heading: qsTr("Deixar os agentes prontos")
            detail: qsTr("Ao abrir uma conversa ou clicar no campo de mensagem, o agente já vai subindo, e depois de uma conversa ele fica pronto por até 30 minutos para a próxima. Responde mais rápido, mas mantém processos abertos. Vem ligado; desligue para economizar memória.")
            checked: Chat.warming
            onToggled: on => Chat.warming = on
        }

        SectionLabel {
            Layout.topMargin: Theme.pad
            text: qsTr("Se o zabot estava fechado na hora")
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: missedText.implicitHeight + 28
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            Text {
                textFormat: Text.PlainText
                id: missedText
                x: 16
                y: 14
                width: parent.width - 32
                wrapMode: Text.Wrap
                color: Theme.muted
                font.pixelSize: Theme.fontBody
                lineHeight: 1.25
                text: qsTr("Ao abrir de novo, cada rotina segue a própria regra: rodar uma vez para recuperar o que perdeu (dentro da tolerância dela) ou pular. Uma execução que estava no meio é dada como interrompida e não se repete sozinha. A regra de cada uma fica em Rotinas, em “Quando algo sai do previsto”.")
            }
        }

        SectionLabel {
            Layout.topMargin: Theme.pad
            text: root.routines.length === 0 ? "Nenhuma rotina com agenda" : "Rotinas com agenda (" + root.routines.length + ")"
        }
        Repeater {
            model: root.routines
            RowLayout {
                id: line
                required property var modelData
                Layout.fillWidth: true
                spacing: Theme.pad
                Avatar {
                    size: 24
                    icon: line.modelData.botIcon
                    color: line.modelData.botColor
                }
                Text {
                    Layout.fillWidth: true
                    text: line.modelData.name + "  ·  " + line.modelData.scheduleText
                    textFormat: Text.PlainText
                    color: Theme.secondary
                    font.pixelSize: Theme.fontBody
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    text: line.modelData.next !== "" ? "próxima " + line.modelData.next : ""
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
                Chip {
                    text: line.modelData.missed === "run_once" ? "recupera" : "pula"
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.padLarge
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: Routines.live ? "Este zabot é quem dispara as rotinas deste diretório de dados."
                                    : "Outro processo do zabot (bot serve) dispara as rotinas deste diretório de dados."
            }
            AppButton {
                text: qsTr("Sair do zabot")
                kind: "ghost"
                onClicked: quitDialog.ask(null)
            }
        }
    }

    ConfirmDialog {
        id: quitDialog
        heading: qsTr("Sair do zabot?")
        message: qsTr("As conversas e as rotinas param até você abrir de novo. O que estiver no meio é interrompido.")
        confirmText: qsTr("Sair")
        onConfirmed: Background.quit()
    }
}
