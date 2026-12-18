import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "UsageText.js" as UsageText

// Faixa de uso no rodapé da lista de agentes (DEC-228): "Usado", a marca e o percentual de cada
// provedor conectado ("--" sem valor) e o botão de atualizar. O clique abre o painel de uso.
Rectangle {
    id: root
    /// "Gerenciar Contas…" no painel: abre a tela de provedores.
    signal manageAccounts

    readonly property var providers: Usage.providers
    visible: Usage.available && providers.length > 0
    implicitHeight: visible ? 40 : 0
    color: "transparent"

    Rectangle {
        anchors.top: parent.top
        width: parent.width
        height: 1
        color: Theme.border
    }

    AbstractButton {
        id: strip
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.rightMargin: 40
        hoverEnabled: true
        Accessible.name: qsTr("Uso dos provedores")
        Accessible.description: root.providers.map(p => p.name + " " + p.percentText).join(", ")
        onClicked: panel.opened ? panel.close() : panel.open()
        background: Rectangle {
            color: strip.hovered || panel.opened ? Theme.sheet : "transparent"
        }
        contentItem: RowLayout {
            spacing: 10
            Text {
                Layout.leftMargin: 14
                textFormat: Text.PlainText
                text: qsTr("Usado")
                color: Theme.muted
                font.pixelSize: Theme.fontCaption
                font.weight: Font.DemiBold
            }
            Rectangle {
                implicitWidth: 1
                implicitHeight: 14
                color: Theme.border
            }
            Repeater {
                model: root.providers
                RowLayout {
                    id: entry
                    required property var modelData
                    readonly property int level: UsageText.level(modelData.percent)
                    spacing: 4
                    ProviderLogo {
                        agent: entry.modelData.agent
                        size: 14
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: entry.modelData.percentText
                        color: entry.modelData.percent < 0 ? Theme.faint
                             : entry.level === 2 ? Theme.danger
                             : entry.level === 1 ? Theme.warning : Theme.secondary
                        font.pixelSize: Theme.fontCaption
                        font.features: ({ "tnum": 1 })
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }
        }
    }

    IconButton {
        anchors.right: parent.right
        anchors.rightMargin: 6
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 1
        width: 28
        height: 28
        iconName: "refresh"
        iconSize: 15
        tip: Usage.refreshing ? qsTr("Atualizando…") : qsTr("Atualizar o uso")
        enabled: !Usage.refreshing
        onClicked: Usage.refresh()
    }

    UsagePanel {
        id: panel
        x: 6
        y: -height - 6
        onManageAccounts: {
            close()
            root.manageAccounts()
        }
    }
}
