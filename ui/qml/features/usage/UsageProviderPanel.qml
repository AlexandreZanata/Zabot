import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "UsageText.js" as UsageText

// Painel de um provedor (DEC-228), ao lado de "Uso · todos os agentes": o nome e a hora da
// leitura, o cartão da conta ativa com cada janela de uso e a lista das contas do provedor.
Rectangle {
    id: root
    property string agent: ""
    signal dismiss
    signal manageAccounts

    readonly property var provider: {
        Usage.providers
        return agent !== "" ? Usage.provider(agent) : ({})
    }
    readonly property var accounts: provider.accounts || []
    readonly property var active: UsageText.activeAccount(provider)
    readonly property bool activeHasValue: active !== null && (active.windows || []).length > 0

    width: 320
    height: column.implicitHeight + 2 * Theme.pad
    radius: Theme.radiusLarge
    color: Theme.bg
    border.width: 1
    border.color: Theme.borderStrong

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.pad
        spacing: Theme.gap

        // Cabeçalho.
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            ProviderLogo {
                agent: root.agent
                size: 20
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.provider.name || ""
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    visible: text !== ""
                    textFormat: Text.PlainText
                    text: root.provider.updatedText || ""
                    color: Theme.faint
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideRight
                }
            }
            IconButton {
                iconName: "refresh"
                iconSize: 15
                width: 28
                height: 28
                tip: qsTr("Atualizar este provedor")
                onClicked: Usage.refreshProvider(root.agent)
            }
            IconButton {
                iconName: "close"
                iconSize: 15
                width: 28
                height: 28
                tip: qsTr("Fechar")
                onClicked: root.dismiss()
            }
        }

        // Conta ativa.
        Rectangle {
            Layout.fillWidth: true
            visible: root.active !== null
            implicitHeight: activeColumn.implicitHeight + 2 * Theme.pad
            radius: Theme.radius
            color: Theme.surface

            ColumnLayout {
                id: activeColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.pad
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: root.active ? (root.active.email !== "" ? root.active.email : root.active.label) : ""
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        elide: Text.ElideMiddle
                    }
                    Chip {
                        visible: root.active !== null && root.active.plan !== ""
                        text: root.active ? root.active.plan : ""
                    }
                }

                Repeater {
                    model: root.active ? (root.active.windows || []) : []
                    ColumnLayout {
                        id: windowItem
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: windowItem.modelData.label
                                color: Theme.secondary
                                font.pixelSize: Theme.fontSmall
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: text !== ""
                                textFormat: Text.PlainText
                                text: UsageText.resetText(windowItem.modelData.resetIn)
                                color: Theme.faint
                                font.pixelSize: Theme.fontCaption
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            UsageMeter {
                                Layout.fillWidth: true
                                percent: windowItem.modelData.percent
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: windowItem.modelData.percentText
                                color: Theme.text
                                font.pixelSize: Theme.fontSmall
                                font.weight: Font.DemiBold
                                font.features: ({ "tnum": 1 })
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: root.active !== null && !root.activeHasValue
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: root.active ? UsageText.stateText(root.active.state)
                                        + (root.active.detail !== "" ? ". " + root.active.detail : "")
                                      : ""
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
            }
        }

        // Contas.
        SectionLabel {
            Layout.topMargin: 2
            text: qsTr("Contas")
        }
        ScrollView {
            id: accountsScroll
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(accountsColumn.implicitHeight, 220)
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                id: accountsColumn
                width: accountsScroll.availableWidth
                spacing: 2
                Repeater {
                    model: root.accounts
                    RowLayout {
                        id: accountItem
                        required property var modelData
                        readonly property bool hasValue: modelData.percent >= 0
                        Layout.fillWidth: true
                        implicitHeight: 32
                        spacing: 8
                        Item {
                            implicitWidth: 16
                            implicitHeight: 16
                            Icon {
                                anchors.centerIn: parent
                                visible: accountItem.modelData.active
                                name: "check"
                                size: 14
                                color: Theme.success
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: accountItem.modelData.email !== "" ? accountItem.modelData.email
                                                                     : accountItem.modelData.label
                            color: accountItem.modelData.active ? Theme.text : Theme.secondary
                            font.pixelSize: Theme.fontSmall
                            font.weight: accountItem.modelData.active ? Font.DemiBold : Font.Normal
                            elide: Text.ElideMiddle
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: accountItem.hasValue ? accountItem.modelData.percentText
                                : !accountItem.modelData.verified ? qsTr("Não verificado")
                                : UsageText.stateText(accountItem.modelData.state)
                            color: accountItem.hasValue ? Theme.text : Theme.faint
                            font.pixelSize: Theme.fontCaption
                            font.features: ({ "tnum": 1 })
                        }
                    }
                }
            }
        }

        AppButton {
            Layout.alignment: Qt.AlignRight
            kind: "ghost"
            implicitHeight: 30
            leftPadding: 10
            rightPadding: 10
            font.pixelSize: Theme.fontBody
            text: qsTr("Gerenciar Contas…")
            onClicked: root.manageAccounts()
        }
    }
}
