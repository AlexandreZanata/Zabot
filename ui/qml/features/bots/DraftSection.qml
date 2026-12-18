import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Uma parte do rascunho de bot (DEC-203): o que o agente propôs, com aceitar, editar e pedir de
// novo. O texto vem do agente: sempre como texto simples.
Rectangle {
    id: root
    property string part
    property string heading
    property var draft: ({})
    property bool accepted: false
    property bool working: false
    property bool locked: false
    property bool editing: false
    property bool asking: false
    // Cópia editável da parte enquanto o dono edita.
    property var copy: null

    implicitHeight: body.implicitHeight + 32
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: root.accepted ? Theme.success : Theme.border

    function value() {
        if (part === "identity")
            return { name: draft.name || "", title: draft.title || "" }
        if (part === "instruction")
            return draft.instruction || ""
        return JSON.parse(JSON.stringify(draft[part] || []))
    }

    function startEdit() {
        copy = value()
        editing = true
    }

    function summary() {
        const d = draft
        if (part === "identity")
            return (d.name || "") + (d.title ? "\n" + d.title : "")
        if (part === "instruction")
            return d.instruction || ""
        if (part === "routines") {
            const list = d.routines || []
            if (list.length === 0)
                return qsTr("Nenhuma rotina: o bot só conversa.")
            return list.map(r => "• " + r.title + " (" + (r.cron !== "" ? r.cron : qsTr("só quando pedir")) + ")\n  " + r.instruction).join("\n")
        }
        if (part === "connectors") {
            const list = d.connectors || []
            if (list.length === 0)
                return qsTr("Nenhum conector.")
            return list.map(id => "• " + Drafts.connectorName(id)).join("\n")
        }
        const skills = d.skills || []
        if (skills.length === 0)
            return qsTr("Nenhuma habilidade.")
        return skills.map(s => "• " + (s.name || s.id) + (s.existing ? qsTr(" (da biblioteca)") : qsTr(" (nova)")) + (s.description ? " — " + s.description : "")).join("\n")
    }

    ColumnLayout {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 16
        spacing: Theme.gap

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.heading
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
            }
            Chip {
                visible: root.accepted
                text: qsTr("Aceita")
                tone: "good"
            }
            Chip {
                visible: root.working
                text: qsTr("Refazendo…")
            }
        }

        // --- Leitura ---------------------------------------------------------------------------
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: !root.editing
            text: root.summary()
            wrapMode: Text.Wrap
            color: Theme.secondary
            font.pixelSize: Theme.fontBody
        }

        // --- Edição ----------------------------------------------------------------------------
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.editing && root.copy !== null
            spacing: Theme.gap

            AppTextField {
                Layout.fillWidth: true
                visible: root.part === "identity"
                placeholderText: qsTr("Nome")
                text: root.part === "identity" && root.copy ? root.copy.name : ""
                onTextEdited: root.copy.name = text
            }
            AppTextField {
                Layout.fillWidth: true
                visible: root.part === "identity"
                placeholderText: qsTr("Uma linha sobre o que ele faz")
                text: root.part === "identity" && root.copy ? root.copy.title : ""
                onTextEdited: root.copy.title = text
            }
            AppTextArea {
                id: instructionEdit
                Layout.fillWidth: true
                Layout.preferredHeight: 180
                visible: root.part === "instruction"
                text: root.part === "instruction" && root.copy !== null ? root.copy : ""
            }
            Repeater {
                model: root.editing && Array.isArray(root.copy) ? root.copy.length : 0
                RowLayout {
                    id: row
                    required property int index
                    readonly property var item: root.copy[index]
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    AppTextField {
                        Layout.fillWidth: true
                        visible: root.part === "routines"
                        placeholderText: qsTr("Título")
                        text: root.part === "routines" ? row.item.title : ""
                        onTextEdited: root.copy[row.index].title = text
                    }
                    AppTextField {
                        Layout.preferredWidth: 150
                        visible: root.part === "routines"
                        placeholderText: qsTr("cron (vazio: manual)")
                        text: root.part === "routines" ? row.item.cron : ""
                        onTextEdited: root.copy[row.index].cron = text
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: root.part !== "routines"
                        text: root.part === "connectors" ? Drafts.connectorName(row.item)
                            : root.part === "skills" ? (row.item.name || row.item.id) : ""
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        elide: Text.ElideRight
                    }
                    IconButton {
                        iconName: "close"
                        tip: qsTr("Tirar")
                        onClicked: {
                            const next = root.copy.slice()
                            next.splice(row.index, 1)
                            root.copy = next
                        }
                    }
                }
            }
            RowLayout {
                spacing: Theme.gap
                AppButton {
                    kind: "primary"
                    text: qsTr("Guardar a edição")
                    onClicked: {
                        if (root.part === "instruction")
                            root.copy = instructionEdit.text
                        Drafts.edit(root.part, root.copy)
                        root.editing = false
                        root.copy = null
                    }
                }
                AppButton {
                    text: qsTr("Desistir")
                    onClicked: {
                        root.editing = false
                        root.copy = null
                    }
                }
            }
        }

        // --- Pedir de novo -----------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            visible: root.asking && !root.editing
            spacing: Theme.gap
            AppTextField {
                id: hint
                Layout.fillWidth: true
                placeholderText: qsTr("O que mudar (opcional)")
                onAccepted: send.clicked()
            }
            AppButton {
                id: send
                kind: "primary"
                text: qsTr("Pedir")
                enabled: !root.locked
                onClicked: {
                    Drafts.redo(root.part, hint.text)
                    hint.text = ""
                    root.asking = false
                }
            }
        }

        RowLayout {
            visible: !root.editing
            spacing: Theme.gap
            AppButton {
                kind: root.accepted ? "secondary" : "primary"
                text: root.accepted ? qsTr("Desfazer aceite") : qsTr("Aceitar")
                enabled: !root.locked
                onClicked: Drafts.accept(root.part, !root.accepted)
            }
            AppButton {
                text: qsTr("Editar")
                enabled: !root.locked
                onClicked: root.startEdit()
            }
            AppButton {
                text: qsTr("Pedir de novo")
                enabled: !root.locked
                onClicked: root.asking = !root.asking
            }
        }
    }
}
