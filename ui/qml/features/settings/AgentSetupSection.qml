import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Instalação e contas de um provedor (DEC-114): o que falta, o botão Instalar com a saída do
// instalador oficial e, com o programa instalado, as contas (`AccountsCard`, DEC-229).
ColumnLayout {
    id: root
    property var info: ({})
    property int rev: 0

    readonly property var status: {
        rev
        return Setup.status(info.id)
    }
    readonly property bool installed: info.installed === true
    readonly property bool installing: status.installing === true
    readonly property string loginKind: Setup.loginKind(info.id)

    spacing: Theme.gap
    visible: Setup.available

    Component.onCompleted: {
        Setup.check(info.id)
        if (Setup.accountsSupported(info.id))
            Setup.refreshAccounts(info.id)
    }

    Connections {
        target: Setup
        function onStatusChanged(agent) {
            if (agent === root.info.id)
                root.rev++
        }
        function onFailed(message) {
            root.failure = message
        }
    }
    property string failure: ""

    // --- Instalação -------------------------------------------------------------------------
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        color: root.status.outdated ? Theme.warning : Theme.muted
        font.pixelSize: Theme.fontBody
        text: root.status.checking && !root.status.known ? "Procurando o programa…"
            : (root.status.hint || "")
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.gap
        visible: root.status.known === true && (!root.installed || root.status.outdated === true
                 || (!root.status.cliFound && root.loginKind === "command"))
        AppButton {
            visible: root.status.installable === true && !root.installing
            kind: "accent"
            iconName: "upload"
            text: root.installed ? "Atualizar" : "Baixar"
            enabled: !(root.status.needsNode && !root.status.nodeFound
                       && (root.status.installCommand || "").indexOf("npm ") === 0)
            onClicked: Setup.install(root.info.id)
        }
        AppButton {
            visible: root.installing
            kind: "danger"
            iconName: "stop"
            text: qsTr("Cancelar instalação")
            onClicked: Setup.cancelInstall(root.info.id)
        }
        AppButton {
            visible: (root.status.docsUrl || "") !== ""
            kind: "ghost"
            iconName: "external"
            text: qsTr("Página oficial")
            onClicked: Actions.openWeb(root.status.docsUrl)
        }
        AppButton {
            visible: root.status.needsNode === true && !root.status.nodeFound
            kind: "ghost"
            iconName: "external"
            text: qsTr("Baixar o Node.js")
            onClicked: Actions.openWeb("https://nodejs.org")
        }
        Item {
            Layout.fillWidth: true
        }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: (root.status.installCommand || "") !== "" && (!root.installed || root.installing)
        spacing: Theme.gap
        Text {
            Layout.fillWidth: true
            text: root.status.installCommand || ""
            textFormat: Text.PlainText
            color: Theme.secondary
            font.family: Theme.mono
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.WrapAnywhere
        }
        IconButton {
            iconName: "copy"
            tip: qsTr("Copiar o comando")
            onClicked: Actions.copy(root.status.installCommand)
        }
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        color: Theme.danger
        font.pixelSize: Theme.fontSmall
        text: root.status.error || ""
    }
    ScrollView {
        Layout.fillWidth: true
        Layout.preferredHeight: 160
        visible: (root.status.log || "") !== ""
        clip: true
        TextArea {
            readOnly: true
            textFormat: TextEdit.PlainText
            text: root.status.log || ""
            color: Theme.secondary
            font.family: Theme.mono
            font.pixelSize: Theme.fontSmall
            wrapMode: TextEdit.WrapAnywhere
            background: Rectangle {
                radius: Theme.radiusSmall
                color: Theme.sheet
            }
            onTextChanged: cursorPosition = length
        }
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: root.installing
        wrapMode: Text.Wrap
        color: Theme.faint
        font.pixelSize: Theme.fontSmall
        text: qsTr("O instalador oficial roda com o seu usuário, sem permissão de administrador. Pode levar alguns minutos.")
    }

    // --- Contas (DEC-229) -------------------------------------------------------------------
    AccountsCard {
        Layout.fillWidth: true
        visible: root.installed
        info: root.info
        onActed: root.failure = ""
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: text !== ""
        wrapMode: Text.Wrap
        color: Theme.danger
        font.pixelSize: Theme.fontSmall
        text: root.failure
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: root.installed && Setup.accountsSupported(root.info.id)
        wrapMode: Text.Wrap
        color: Theme.faint
        font.pixelSize: Theme.fontSmall
        text: qsTr("Cada conta guarda o próprio login numa pasta só dela. A conta ativa vale para as conversas novas; cada agente pode escolher outra nas configurações dele.")
    }
}
