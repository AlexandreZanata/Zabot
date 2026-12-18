import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Cria ou edita uma habilidade da biblioteca: nome, quando usar e o passo a passo em Markdown.
// `skillId` vazio cria. `done()` sai depois de salvar ou apagar.
Item {
    id: root
    property string title: skillId === "" ? "Nova habilidade" : "Editar habilidade"
    property string skillId: ""
    property bool saving: false
    signal done(string id)

    readonly property bool valid: nameField.text.trim() !== "" && bodyField.text.trim() !== ""

    Component.onCompleted: {
        const list = Knowledge.skills
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === skillId) {
                nameField.text = list[i].name
                whenField.text = list[i].description
                bodyField.text = list[i].body
            }
        }
    }

    Connections {
        target: Knowledge
        enabled: root.saving
        function onSkillSaved(id) {
            root.saving = false
            root.done(id)
        }
        function onSaved(what) {
            if (what === "skill") {
                root.saving = false
                root.done("")
            }
        }
        function onFailed(message, what) {
            if (what === "" || what === "skill")
                root.saving = false
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: 6

        SectionLabel {
            text: qsTr("Nome")
        }
        AppTextField {
            id: nameField
            Layout.fillWidth: true
            maximumLength: 80
            placeholderText: qsTr("Ex.: Revisar contrato")
        }
        SectionLabel {
            Layout.topMargin: 8
            text: qsTr("Quando usar")
        }
        AppTextField {
            id: whenField
            Layout.fillWidth: true
            maximumLength: 400
            placeholderText: qsTr("Uma linha: é o que o agente lê para decidir usar a habilidade.")
        }
        SectionLabel {
            Layout.topMargin: 8
            text: qsTr("Passo a passo")
        }
        AppTextArea {
            id: bodyField
            Layout.fillWidth: true
            Layout.fillHeight: true
            placeholder: qsTr("Em Markdown: o que fazer, em que ordem, e como deve ficar o resultado.")
            area.font.family: Theme.mono
            area.font.pixelSize: Theme.fontBody
            area.textFormat: TextEdit.PlainText
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            spacing: Theme.gap
            AppButton {
                visible: root.skillId !== ""
                text: qsTr("Excluir")
                kind: "ghost"
                enabled: !root.saving
                onClicked: {
                    root.saving = true
                    Knowledge.removeSkill(root.skillId)
                }
            }
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                text: root.saving ? "Salvando..." : "Salvar"
                kind: "primary"
                enabled: root.valid && !root.saving
                onClicked: {
                    root.saving = true
                    Knowledge.saveSkill({
                        id: root.skillId,
                        name: nameField.text,
                        description: whenField.text,
                        body: bodyField.text
                    })
                }
            }
        }
    }
}