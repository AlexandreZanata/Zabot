import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// As instruções do dono para o bot: o arquivo AGENTS.md do diretório de trabalho dele.
Item {
    id: root
    property string title: "Instruções"
    property string botId: ""
    readonly property string stored: {
        Knowledge.revision
        return Knowledge.instructions(botId)
    }
    readonly property bool dirty: editor.text !== stored
    property bool saving: false

    Component.onCompleted: editor.text = stored

    Connections {
        target: Knowledge
        enabled: root.saving
        function onSaved(what) {
            if (what === "instructions")
                root.saving = false
        }
        function onFailed(message, what) {
            if (what === "" || what === "instructions")
                root.saving = false
        }
    }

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
            text: qsTr("Como o agente deve trabalhar: tom, regras, o que fazer sempre e o que nunca fazer. Vale para todos os modelos e fica no arquivo AGENTS.md da pasta dele.")
        }
        AppTextArea {
            id: editor
            Layout.fillWidth: true
            Layout.fillHeight: true
            placeholder: "Ex.: Responda sempre em tópicos curtos.\nAntes de apagar um arquivo, pergunte."
            area.font.family: Theme.mono
            area.font.pixelSize: Theme.fontBody
            area.textFormat: TextEdit.PlainText
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                color: root.dirty ? Theme.warning : Theme.faint
                font.pixelSize: Theme.fontSmall
                text: root.dirty ? "Alterações não salvas" : (root.stored === "" ? "Sem instruções" : "Salvo")
            }
            AppButton {
                text: qsTr("Desfazer")
                kind: "ghost"
                visible: root.dirty
                onClicked: editor.text = root.stored
            }
            AppButton {
                text: root.saving ? "Salvando..." : "Salvar"
                kind: "primary"
                enabled: root.dirty && !root.saving
                onClicked: {
                    root.saving = true
                    Knowledge.saveInstructions(root.botId, editor.text)
                }
            }
        }
    }
}