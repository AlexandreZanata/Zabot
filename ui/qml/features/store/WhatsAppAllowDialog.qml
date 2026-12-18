import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Permitir alguém a escrever para um número do WhatsApp (DEC-97): um contato (o zabot confere se
// o número tem WhatsApp) ou um grupo de que o número participa.
Popup {
    id: root
    /// O canal (DEC-101, DEC-240): `WhatsApp`, `Telegram` ou `Discord`.
    property var channel: WhatsApp
    /// No Discord, o "grupo" é um canal de servidor.
    readonly property bool discord: channel.platform === "discord"
    property string number: ""
    property string numberName: ""
    /// `contact` ou `group`.
    property string kind: "contact"
    property var allowed: []
    property bool busy: false
    property bool readOnly: false
    property string error: ""
    property var groups: []
    property bool loading: false
    property var justAdded: []

    function begin(which) {
        kind = which
        error = ""
        busy = false
        readOnly = false
        justAdded = []
        nameField.text = ""
        phoneField.text = ""
        search.text = ""
        open()
        if (which === "group") {
            loading = true
            groups = []
            root.channel.loadGroups(number)
        } else {
            phoneField.forceActiveFocus()
        }
    }
    function isAllowed(jid) {
        return allowed.some(a => a.id === jid) || justAdded.indexOf(jid) >= 0
    }

    readonly property var shown: {
        const needle = search.text.trim().toLowerCase()
        return groups.filter(g => needle === "" || g.name.toLowerCase().indexOf(needle) >= 0)
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent ? parent.width - 48 : 480)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Connections {
        target: root.channel
        enabled: root.opened
        function onAdded(number) {
            if (number !== root.number)
                return
            root.busy = false
            if (root.kind === "contact")
                root.close()
        }
        function onFailed(message) {
            root.busy = false
            root.loading = false
            root.error = message
        }
        function onGroupsLoaded(number, list) {
            if (number !== root.number)
                return
            root.loading = false
            root.groups = list
        }
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }

    contentItem: ColumnLayout {
        spacing: Theme.pad

        RowLayout {
            Layout.fillWidth: true
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.kind === "contact" ? "Adicionar contato" : root.discord ? "Adicionar canal" : "Adicionar grupo"
                color: Theme.text
                font.pixelSize: Theme.fontHeading
                font.weight: Font.DemiBold
            }
            IconButton {
                iconName: "close"
                tip: qsTr("Fechar")
                onClicked: root.close()
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.kind === "contact"
                  ? "Esta pessoa poderá escrever para " + root.numberName + " e passar trabalho aos seus agentes."
                  : (root.discord ? "No canal" : "No grupo") + ", o zabot responde quando alguém menciona " + root.numberName + " ou responde a uma mensagem dele."
            color: Theme.muted
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }

        // Contato.
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.kind === "contact"
            spacing: Theme.gap
            Text {
                textFormat: Text.PlainText
                text: "Número do " + root.channel.name
                color: Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
            }
            AppTextField {
                id: phoneField
                Layout.fillWidth: true
                placeholderText: "+55 11 91234-5678"
                inputMethodHints: Qt.ImhDialableCharactersOnly
            }
            Text {
                textFormat: Text.PlainText
                Layout.topMargin: 6
                text: qsTr("Nome (opcional)")
                color: Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
            }
            AppTextField {
                id: nameField
                Layout.fillWidth: true
                placeholderText: qsTr("Como você chama esta pessoa")
                maximumLength: 60
            }
            SegmentedTabs {
                Layout.topMargin: 6
                tabs: [{ key: "tasks", title: qsTr("Pode dar tarefas") }, { key: "read", title: qsTr("Somente leitura") }]
                current: root.readOnly ? "read" : "tasks"
                onPicked: key => root.readOnly = key === "read"
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.readOnly ? "O Orquestrador responde, mas não começa trabalho com ferramentas nem pede a colegas."
                                    : "O Orquestrador trata as mensagens como pedidos e pode passar o trabalho aos colegas."
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }

        // Grupo.
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.kind === "group"
            spacing: Theme.gap
            AppTextField {
                id: search
                Layout.fillWidth: true
                placeholderText: root.discord ? qsTr("Buscar canais") : qsTr("Buscar grupos")
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(320, Math.max(64, contentHeight))
                clip: true
                model: root.shown
                spacing: 2
                ScrollBar.vertical: ScrollBar {}
                delegate: RowLayout {
                    id: groupRow
                    required property var modelData
                    width: ListView.view.width
                    height: 48
                    spacing: Theme.gap
                    Rectangle {
                        implicitWidth: 32
                        implicitHeight: 32
                        radius: 16
                        color: Theme.hover
                        Icon {
                            anchors.centerIn: parent
                            name: "chat"
                            size: 16
                            color: Theme.secondary
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: groupRow.modelData.name || "Grupo sem nome"
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: groupRow.modelData.members + " participantes"
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    AppButton {
                        implicitHeight: 30
                        readonly property bool done: root.isAllowed(groupRow.modelData.jid)
                        enabled: !done
                        iconName: done ? "check" : "plus"
                        text: done ? "Adicionado" : "Adicionar"
                        onClicked: {
                            root.justAdded = root.justAdded.concat([groupRow.modelData.jid])
                            root.channel.addGroup(root.number, groupRow.modelData.jid, groupRow.modelData.name)
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: root.loading || root.shown.length === 0
                horizontalAlignment: Text.AlignHCenter
                text: root.discord ? (root.loading ? "Lendo os canais…"
                                      : root.groups.length === 0 ? "O bot ainda não está em nenhum servidor. Use “Adicionar ao servidor” e tente de novo."
                                      : "Nenhum canal tem este nome.")
                    : root.loading ? "Lendo os grupos…"
                    : root.groups.length === 0 ? "Este número não participa de nenhum grupo."
                    : "Nenhum grupo tem este nome."
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: root.error !== ""
            text: root.error
            color: Theme.danger
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                kind: "ghost"
                text: root.kind === "contact" ? "Cancelar" : "Pronto"
                onClicked: root.close()
            }
            AppButton {
                visible: root.kind === "contact"
                kind: "primary"
                text: root.busy ? "Conferindo…" : "Adicionar"
                enabled: !root.busy && phoneField.text.trim() !== ""
                onClicked: {
                    root.busy = true
                    root.error = ""
                    root.channel.addContact(root.number, phoneField.text, nameField.text, root.readOnly)
                }
            }
        }
    }
}
