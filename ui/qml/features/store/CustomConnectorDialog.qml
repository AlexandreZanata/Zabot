import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Um conector que não está no catálogo: um servidor MCP remoto (endereço https) ou um comando
// local. `added(id)` avisa quando ele passou a existir.
Popup {
    id: root
    property string kind: "remote"
    property bool login: true
    property bool busy: false
    property string error: ""
    signal added(string id)

    readonly property bool valid: nameField.text.trim() !== ""
        && (kind === "remote" ? urlField.text.trim() !== "" : commandField.text.trim() !== "")

    function begin() {
        nameField.text = ""
        urlField.text = ""
        commandField.text = ""
        argsField.text = ""
        kind = "remote"
        login = true
        error = ""
        busy = false
        open()
        nameField.forceActiveFocus()
    }
    function submit() {
        if (!valid || busy)
            return
        error = ""
        busy = true
        const spec = { name: nameField.text.trim() }
        if (kind === "remote") {
            spec.url = urlField.text.trim()
            spec.auth = login ? "oauth" : "none"
        } else {
            spec.command = commandField.text.trim()
            spec.args = argsField.text.split("\n").map(line => line.trim()).filter(line => line !== "")
            spec.auth = "none"
        }
        Connectors.addCustom(spec)
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 48 : 520)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape

    Connections {
        target: Connectors
        enabled: root.opened
        function onCustomAdded(id) {
            root.busy = false
            root.close()
            root.added(id)
        }
        function onFailed(message) {
            root.busy = false
            root.error = message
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

    component Label: Text {
        color: Theme.text
        font.pixelSize: Theme.fontBody
        font.weight: Font.Medium
    }
    component Hint: Text {
        Layout.fillWidth: true
        color: Theme.faint
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
    }

    contentItem: ColumnLayout {
        spacing: Theme.gap

        RowLayout {
            Layout.fillWidth: true
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Adicionar app personalizado")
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
        Hint {
            text: qsTr("Qualquer servidor MCP vira um app dos seus agentes. Como o zabot não conhece as ferramentas dele, todas pedem a sua confirmação antes de rodar.")
        }

        Label {
            textFormat: Text.PlainText
            Layout.topMargin: Theme.gap
            text: qsTr("Nome")
        }
        AppTextField {
            id: nameField
            Layout.fillWidth: true
            placeholderText: qsTr("Como ele aparece na loja")
            Accessible.name: qsTr("Nome")
        }

        SegmentedTabs {
            Layout.topMargin: Theme.gap
            current: root.kind
            tabs: [
                { key: "remote", title: qsTr("Servidor remoto") },
                { key: "local", title: qsTr("Comando local") }
            ]
            onPicked: key => root.kind = key
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.kind === "remote"
            spacing: 6
            Label {
                textFormat: Text.PlainText
                text: qsTr("Endereço do servidor")
            }
            AppTextField {
                id: urlField
                Layout.fillWidth: true
                placeholderText: qsTr("https://…")
                Accessible.name: qsTr("Endereço do servidor")
                onAccepted: root.submit()
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Theme.gap
                spacing: Theme.pad
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        textFormat: Text.PlainText
                        text: qsTr("Entrar pelo navegador")
                    }
                    Hint {
                        text: qsTr("Ligado, o servidor pede login com a sua conta. Desligue só se ele for aberto.")
                    }
                }
                Switch {
                    checked: root.login
                    Accessible.name: qsTr("Entrar pelo navegador")
                    onToggled: root.login = checked
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.kind === "local"
            spacing: 6
            Label {
                textFormat: Text.PlainText
                text: qsTr("Comando")
            }
            AppTextField {
                id: commandField
                Layout.fillWidth: true
                placeholderText: qsTr("Programa que inicia o servidor")
                Accessible.name: qsTr("Comando")
            }
            Label {
                textFormat: Text.PlainText
                Layout.topMargin: Theme.gap
                text: qsTr("Argumentos")
            }
            AppTextArea {
                id: argsField
                Layout.fillWidth: true
                placeholder: qsTr("Um por linha")
                Accessible.name: qsTr("Argumentos")
            }
            Hint {
                text: qsTr("O comando roda no seu computador, com o seu usuário. Adicione só o que você confia.")
                color: Theme.warning
            }
        }

        Text {
            Layout.fillWidth: true
            visible: root.error !== ""
            text: root.error
            textFormat: Text.PlainText
            color: Theme.danger
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                kind: "ghost"
                text: qsTr("Cancelar")
                onClicked: root.close()
            }
            AppButton {
                kind: "primary"
                text: root.busy ? "Adicionando…" : "Adicionar"
                enabled: root.valid && !root.busy && Connectors.available
                onClicked: root.submit()
            }
        }
    }
}
