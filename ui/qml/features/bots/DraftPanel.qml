import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Criação por descrição (DEC-203): o dono descreve o bot, o agente escolhido propõe o rascunho e
// cada parte é aceita, editada ou pedida de novo. O bot só é criado com todas aceitas.
ColumnLayout {
    id: root
    // Quem responde ao pedido e roda o bot criado (os do formulário de criação).
    property string agent: ""
    property string model: ""
    property string effort: ""
    signal created(string id)
    // O dono trocou quem responde (quem usa guarda a escolha).
    signal chose(string agent, string model, string effort)

    readonly property var parts: [
        { key: "identity", title: qsTr("Nome e apresentação") },
        { key: "instruction", title: qsTr("Instruções") },
        { key: "routines", title: qsTr("Rotinas") },
        { key: "connectors", title: qsTr("Conectores") },
        { key: "skills", title: qsTr("Habilidades") }
    ]

    spacing: Theme.pad

    Connections {
        target: Drafts
        function onCreated(id) {
            description.text = ""
            root.created(id)
        }
    }

    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.muted
        font.pixelSize: Theme.fontBody
        text: qsTr("Conte o que o bot deve fazer, quando e com quais serviços. O agente propõe nome, instruções, rotinas, conectores e habilidades; nada é gravado até você aceitar cada parte.")
    }

    AppTextArea {
        id: description
        Layout.fillWidth: true
        Layout.preferredHeight: 140
        placeholder: qsTr("Ex.: todo dia útil às 8h, leia meus e-mails novos e me mande um resumo com o que precisa de resposta.")
        enabled: !Drafts.busy
    }

    RowLayout {
        spacing: Theme.gap
        ModelButton {
            agent: root.agent
            model: root.model
            effort: root.effort
            onPicked: (agent, model, effort) => root.chose(agent, model, effort)
        }
        AppButton {
            kind: "primary"
            text: Drafts.working === "all" ? qsTr("Pensando…")
                : Drafts.hasDraft ? qsTr("Gerar outro rascunho") : qsTr("Gerar rascunho")
            enabled: !Drafts.busy && description.text.trim() !== "" && root.agent !== ""
            onClicked: Drafts.generate(description.text, root.agent)
        }
        AppButton {
            visible: Drafts.busy
            text: qsTr("Cancelar")
            onClicked: Drafts.cancel()
        }
        AppButton {
            visible: Drafts.hasDraft && !Drafts.busy
            text: qsTr("Descartar")
            onClicked: Drafts.clear()
        }
    }

    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: Drafts.error !== ""
        wrapMode: Text.Wrap
        color: Theme.danger
        font.pixelSize: Theme.fontBody
        text: Drafts.error
    }

    Repeater {
        model: Drafts.hasDraft ? root.parts : []
        DraftSection {
            required property var modelData
            Layout.fillWidth: true
            part: modelData.key
            heading: modelData.title
            draft: Drafts.draft
            accepted: Drafts.accepted[modelData.key] === true
            working: Drafts.working === modelData.key
            locked: Drafts.busy || Drafts.saving
        }
    }

    AppButton {
        Layout.alignment: Qt.AlignHCenter
        Layout.topMargin: Theme.pad
        visible: Drafts.hasDraft
        implicitHeight: 44
        leftPadding: 28
        rightPadding: 28
        kind: "primary"
        text: Drafts.saving ? qsTr("Criando…")
            : Drafts.readyToSave ? qsTr("Criar agente") : qsTr("Aceite todas as partes para criar")
        enabled: Drafts.readyToSave
        onClicked: Drafts.create(root.agent, root.model, root.effort, Bots.systemZone())
    }
}
