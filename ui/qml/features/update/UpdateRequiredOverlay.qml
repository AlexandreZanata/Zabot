import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Bloqueio da atualização obrigatória (DEC-239): esta versão está abaixo do mínimo ou foi
// revogada. Cobre a janela e só deixa baixar, reiniciar ou sair. Num build sem lançador, avisa
// e deixa continuar (desenvolvimento).
Rectangle {
    id: root
    signal quitRequested()

    property bool dismissed: false
    visible: Updates.available && Updates.requirement === "required" && !(dismissed && !Updates.canApply)
    color: Theme.scrim
    z: 1000

    // Engole cliques e rolagem: nada atrás responde.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(480, root.width - 48)
        implicitHeight: content.implicitHeight + 2 * Theme.padLarge
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong

        ColumnLayout {
            id: content
            x: Theme.padLarge
            y: Theme.padLarge
            width: parent.width - 2 * Theme.padLarge
            spacing: Theme.pad

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Atualização obrigatória")
                color: Theme.text
                font.pixelSize: Theme.fontHeading
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                lineHeight: 1.25
                color: Theme.muted
                font.pixelSize: Theme.fontBody
                text: qsTr("A versão %1 não é mais suportada. Atualize para a %2 para continuar usando o zabot. Suas conversas, bots e configurações ficam como estão.").arg(Updates.current).arg(Updates.latest)
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: Updates.notes !== ""
                wrapMode: Text.Wrap
                maximumLineCount: 8
                elide: Text.ElideRight
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                text: Updates.notes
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
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Updates.phase === "failed" ? Theme.danger : Theme.faint
                font.pixelSize: Theme.fontSmall
                text: Updates.phase === "downloading" ? Updates.progressText : Updates.detail
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Theme.gap
                spacing: Theme.gap
                AppButton {
                    kind: "ghost"
                    text: Updates.canApply ? qsTr("Sair do zabot") : qsTr("Continuar assim")
                    onClicked: Updates.canApply ? root.quitRequested() : (root.dismissed = true)
                }
                Item {
                    Layout.fillWidth: true
                }
                AppButton {
                    visible: Updates.phase === "failed" || Updates.phase === "up_to_date"
                    text: qsTr("Tentar de novo")
                    onClicked: Updates.check()
                }
                AppButton {
                    visible: Updates.canApply && Updates.phase === "available"
                    kind: "primary"
                    text: qsTr("Baixar")
                    onClicked: Updates.download()
                }
                AppButton {
                    visible: Updates.canApply && Updates.phase === "ready"
                    kind: "primary"
                    text: qsTr("Reiniciar e atualizar")
                    onClicked: Updates.restart(true)
                }
                AppButton {
                    visible: Updates.phase === "downloading" || Updates.phase === "applying" || Updates.phase === "checking"
                    kind: "primary"
                    enabled: false
                    text: Updates.phase === "applying" ? qsTr("Reiniciando…") : qsTr("Aguarde…")
                }
            }
        }
    }
}
