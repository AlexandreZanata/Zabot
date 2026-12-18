import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "ProviderStatus.js" as ProviderStatus

// A página de um provedor (DEC-235): "Provedores › Nome", a marca com o estado, quantos agentes o
// usam, o cartão de login (Baixar, Confiar, Página oficial) e os detalhes (contas, modelos,
// ambiente, comando).
Flickable {
    id: root
    property var info: ({})
    property bool isDefault: false
    property int rev: 0

    signal back

    readonly property var status: {
        rev
        return Setup.available ? Setup.status(info.id) : ({})
    }
    readonly property bool installing: status.installing === true
    readonly property int users: {
        rev
        return Bots.everyone().filter(b => b.agent === info.id).length
    }
    readonly property string email: {
        rev
        const p = Usage ? Usage.provider(info.id) : ({})
        const accounts = p.accounts || []
        for (let i = 0; i < accounts.length; ++i) {
            if (accounts[i].active && (accounts[i].email || "") !== "")
                return accounts[i].email
        }
        return ""
    }

    Component.onCompleted: {
        if (Setup.available)
            Setup.check(info.id)
    }
    Connections {
        target: Setup.available ? Setup : null
        function onStatusChanged(agent) {
            if (agent === root.info.id)
                root.rev++
        }
    }
    Connections {
        target: Usage
        function onChanged() {
            root.rev++
        }
    }

    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: column
        x: Math.max(32, (root.width - width) / 2)
        y: 20
        width: Math.min(820, root.width - 64)
        spacing: Theme.pad

        // Trilha: Provedores › Nome.
        RowLayout {
            spacing: 6
            AbstractButton {
                id: crumb
                hoverEnabled: true
                implicitHeight: 28
                implicitWidth: crumbText.implicitWidth + 20
                onClicked: root.back()
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: crumb.hovered ? Theme.hover : Theme.raised
                }
                contentItem: Text {
                    id: crumbText
                    textFormat: Text.PlainText
                    text: qsTr("Provedores")
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Icon {
                name: "chevron-right"
                size: 14
                color: Theme.muted
            }
            Text {
                textFormat: Text.PlainText
                text: root.info.name
                color: Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
            }
        }

        // Cabeçalho.
        RowLayout {
            Layout.topMargin: Theme.pad
            spacing: 14
            Rectangle {
                implicitWidth: 56
                implicitHeight: 56
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                ProviderLogo {
                    anchors.centerIn: parent
                    agent: root.info.id
                    size: 28
                }
            }
            ColumnLayout {
                spacing: 4
                RowLayout {
                    spacing: 8
                    Text {
                        textFormat: Text.PlainText
                        text: root.info.name
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                    }
                    Chip {
                        text: "● " + ProviderStatus.pill(root.info, root.status)
                        tone: ProviderStatus.tone(root.info, root.status)
                    }
                    Chip {
                        visible: root.isDefault
                        text: qsTr("padrão")
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    text: root.users === 0 ? qsTr("Nenhum agente usa")
                        : root.users === 1 ? qsTr("Usado por 1 agente")
                        : qsTr("Usado por %1 agentes").arg(root.users)
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
            }
        }

        // Login.
        SectionLabel {
            Layout.topMargin: Theme.pad
            text: qsTr("Login")
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 64
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 12
                spacing: Theme.pad
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    text: root.installing ? qsTr("Baixando…")
                        : ProviderStatus.text(root.info, root.status, root.email)
                }
                AppButton {
                    visible: !root.info.installed && root.status.installable === true && !root.installing
                    kind: "primary"
                    text: qsTr("Baixar")
                    onClicked: Setup.install(root.info.id)
                }
                AppButton {
                    visible: root.installing
                    kind: "danger"
                    text: qsTr("Cancelar")
                    onClicked: Setup.cancelInstall(root.info.id)
                }
                AppButton {
                    visible: root.info.installed && root.status.outdated === true
                             && root.status.installable === true && !root.installing
                    kind: "primary"
                    text: qsTr("Atualizar")
                    onClicked: Setup.install(root.info.id)
                }
                AppButton {
                    visible: !root.info.installed && root.status.installable !== true
                             && (root.status.docsUrl || "") !== ""
                    kind: "ghost"
                    iconName: "external"
                    text: qsTr("Página oficial")
                    onClicked: Actions.openWeb(root.status.docsUrl)
                }
                AppButton {
                    visible: root.info.installed && !root.info.trusted
                    kind: "primary"
                    text: qsTr("Confiar")
                    onClicked: Bots.trust(root.info.id)
                }
                AppSwitch {
                    visible: root.info.installed && root.info.trusted
                    checked: root.info.enabled
                    Accessible.name: "Usar " + root.info.name
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: checked ? "Aparece nos seletores" : "Fora dos seletores"
                    onToggled: Bots.setAgentEnabled(root.info.id, checked)
                }
            }
        }

        // Detalhes: instalação com a saída, contas, modelos, ambiente e comando.
        ProviderCard {
            Layout.fillWidth: true
            Layout.topMargin: Theme.pad
            info: root.info
            isDefault: root.isDefault
            detail: true
        }
    }
}
