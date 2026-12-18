import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Atualizações (DEC-239): a versão atual, a verificação, o download, o reinício, o canal e o
// download automático.
Flickable {
    id: root
    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    readonly property bool busyPhase: Updates.phase === "checking" || Updates.phase === "downloading" || Updates.phase === "applying"

    component Card: Rectangle {
        default property alias content: inner.data
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight + 32
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
        ColumnLayout {
            id: inner
            x: 16
            y: 16
            width: parent.width - 32
            spacing: 10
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
            heading: qsTr("Atualizações")
            subtitle: qsTr("O zabot procura versões novas ao abrir e a cada 6 horas. Só baixa pacotes assinados pela equipe do zabot, e nada sobre você é enviado.")
        }

        Card {
            Layout.topMargin: Theme.pad
            visible: Updates.rolledBack !== ""
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.warning
                font.pixelSize: Theme.fontBody
                text: qsTr("A versão %1 não abriu direito e o zabot voltou para a anterior. Seus dados estão como antes.").arg(Updates.rolledBack)
            }
        }

        Card {
            Layout.topMargin: Updates.rolledBack !== "" ? 0 : Theme.pad
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.pad
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: qsTr("zabot %1").arg(Updates.current)
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: Updates.detail
                        color: Updates.phase === "failed" ? Theme.danger : Theme.muted
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: Updates.checkedText
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                    }
                }
                AppButton {
                    // Com bots trabalhando, o principal espera eles terminarem.
                    visible: Updates.phase === "ready" && Updates.canApply && Updates.busy > 0 && !Updates.restartWhenIdle
                    kind: "ghost"
                    text: qsTr("Reiniciar agora")
                    onClicked: busyDialog.open()
                }
                AppButton {
                    visible: Updates.phase === "ready" && Updates.canApply && !Updates.restartWhenIdle
                    kind: "primary"
                    text: Updates.busy > 0 ? qsTr("Reiniciar quando terminarem") : qsTr("Reiniciar agora")
                    onClicked: Updates.restart(false)
                }
                AppButton {
                    visible: Updates.phase === "available" && Updates.canApply
                    kind: "primary"
                    text: qsTr("Baixar")
                    onClicked: Updates.download()
                }
                AppButton {
                    visible: Updates.available && Updates.phase !== "unsupported" && Updates.phase !== "ready"
                    enabled: !root.busyPhase
                    iconName: "refresh"
                    text: qsTr("Verificar agora")
                    onClicked: Updates.check()
                }
            }

            ProgressBar {
                Layout.fillWidth: true
                visible: Updates.phase === "downloading"
                from: 0
                to: 1
                value: Updates.progress
            }
            Text {
                textFormat: Text.PlainText
                visible: Updates.phase === "downloading" && text !== ""
                text: Updates.progressText
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
            RowLayout {
                visible: Updates.restartWhenIdle
                Layout.fillWidth: true
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Reinicia sozinho quando os bots terminarem (%1 trabalhando).").arg(Updates.busy)
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                }
                AppButton {
                    kind: "ghost"
                    text: qsTr("Cancelar")
                    onClicked: Updates.cancelRestart()
                }
            }
        }

        Card {
            visible: Updates.notes !== "" || Updates.notesUrl !== ""
            Text {
                textFormat: Text.PlainText
                text: qsTr("Novidades da versão %1").arg(Updates.latest)
                color: Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: Updates.notes !== ""
                text: Updates.notes
                color: Theme.muted
                font.pixelSize: Theme.fontBody
                wrapMode: Text.Wrap
                lineHeight: 1.25
            }
            AppButton {
                visible: Updates.notesUrl !== ""
                kind: "ghost"
                iconName: "external"
                text: qsTr("Ver notas completas")
                onClicked: Updates.openNotes()
            }
        }

        SectionLabel {
            Layout.topMargin: Theme.pad
            text: qsTr("Preferências")
        }

        Card {
            enabled: Updates.available && Updates.phase !== "unsupported"
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.pad
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Baixar atualizações sozinho")
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Baixa em segundo plano e só troca de versão quando você reiniciar. Atualizações obrigatórias baixam sempre.")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                }
                Switch {
                    checked: Updates.autoDownload
                    Accessible.name: qsTr("Baixar atualizações sozinho")
                    onToggled: Updates.autoDownload = checked
                }
            }
        }

        Card {
            enabled: Updates.available && Updates.phase !== "unsupported"
            Text {
                textFormat: Text.PlainText
                text: qsTr("Canal")
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.Medium
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Beta recebe as versões antes, para testar. Voltar para Estável só troca de versão quando sair uma estável mais nova.")
                color: Theme.muted
                font.pixelSize: Theme.fontBody
            }
            SegmentedTabs {
                tabs: [
                    { key: "stable", title: qsTr("Estável") },
                    { key: "beta", title: qsTr("Beta") }
                ]
                current: Updates.channel
                onPicked: key => Updates.channel = key
            }
        }
    }

    ConfirmDialog {
        id: busyDialog
        heading: qsTr("Reiniciar agora?")
        message: qsTr("%1 bot(s) trabalhando agora. Reiniciar interrompe o que estão fazendo.").arg(Updates.busy)
        confirmText: qsTr("Reiniciar assim mesmo")
        destructive: true
        onConfirmed: Updates.restart(true)
    }
}
