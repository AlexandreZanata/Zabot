import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Exporta a definição do agente (sem credenciais) para levar a outro zabot ou guardar uma cópia.
Item {
    id: root
    property string title: "Exportar agente"
    property string botId: ""
    // Onde o último arquivo foi gravado; vazio antes de exportar.
    property string savedAt: ""
    property bool copied: false

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.gap

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Um arquivo com a definição deste agente: nome, função, modelo, reservas, rotinas, regras e os nomes dos apps e das habilidades. Nenhuma credencial vai junto. As instruções, as memórias e as conversas ficam aqui.")
        }
        AppButton {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            text: qsTr("Salvar em Downloads")
            iconName: "upload"
            kind: "primary"
            onClicked: {
                root.copied = false
                root.savedAt = Bots.exportToFile(root.botId)
            }
        }
        AppButton {
            Layout.fillWidth: true
            text: root.copied ? "Copiado" : "Copiar a definição"
            iconName: "copy"
            onClicked: {
                const json = Bots.exportJson(root.botId)
                if (json === "")
                    return
                Actions.copy(json)
                root.copied = true
            }
        }
        Rectangle {
            visible: root.savedAt !== ""
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            implicitHeight: saved.implicitHeight + 2 * Theme.pad
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            ColumnLayout {
                id: saved
                x: Theme.pad
                y: Theme.pad
                width: parent.width - 2 * Theme.pad
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Arquivo salvo")
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.Medium
                }
                Text {
                    Layout.fillWidth: true
                    text: root.savedAt
                    textFormat: Text.PlainText
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WrapAnywhere
                }
                AppButton {
                    text: qsTr("Mostrar na pasta")
                    iconName: "external"
                    onClicked: Actions.openFolder(Bots.exportFolder())
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            wrapMode: Text.Wrap
            color: Theme.faint
            font.pixelSize: Theme.fontSmall
            text: qsTr("Para trazer o arquivo para outro zabot, use o comando “bot import” do zabot-headless. O agente importado entra desligado, para você revisar antes.")
        }
        Item {
            Layout.fillHeight: true
        }
    }
}
