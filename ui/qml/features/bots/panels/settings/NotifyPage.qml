import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Como o agente chama a atenção do dono: a marca de novidade no app e, se a definição dele
// aponta um canal, quando o resultado de uma rotina sai por lá.
Item {
    id: root
    property string title: "Me notificar"
    property string botId: ""
    readonly property var bot: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property bool muted: bot.muted === true
    // Nível de notificação (DEC-192): "tudo" ou "só o que precisa de mim".
    readonly property string level: {
        Attention.revision
        return Attention.level(botId)
    }
    readonly property string channel: bot.notifyChannel || ""
    readonly property var moments: [
        { id: "on_update", label: qsTr("Quando houver novidade"), hint: qsTr("Só quando a rotina tiver algo a contar.") },
        { id: "always", label: qsTr("Sempre"), hint: qsTr("A cada execução, com ou sem novidade.") },
        { id: "on_failure", label: qsTr("Só quando falhar"), hint: "" },
        { id: "never", label: qsTr("Nunca"), hint: "" }
    ]

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Theme.gap

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: qsTr("Neste computador")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                ChoiceRow {
                    Layout.fillWidth: true
                    label: qsTr("Avisar das novidades")
                    hint: qsTr("Respostas e resultados de rotina marcam o agente como não lido e entram na contagem.")
                    chosen: !root.muted
                    onClicked: Bots.setMuted(root.botId, false)
                }
                SettingDivider {}
                ChoiceRow {
                    Layout.fillWidth: true
                    label: qsTr("Silenciado")
                    hint: qsTr("Ele continua trabalhando e as mensagens chegam à conversa, mas não entram na contagem de não lidos.")
                    chosen: root.muted
                    onClicked: Bots.setMuted(root.botId, true)
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad + 2
                Layout.rightMargin: Theme.pad
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: qsTr("Esta escolha fica neste computador e não muda o que o agente faz.")
            }

            SectionLabel {
                visible: Attention.available
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: qsTr("Avisos")
            }
            SettingCard {
                visible: Attention.available
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                ChoiceRow {
                    Layout.fillWidth: true
                    label: qsTr("Tudo")
                    hint: qsTr("Avisa o que precisa de você e também as novidades e falhas do agente.")
                    chosen: root.level !== "needs_me"
                    onClicked: Attention.setLevel(root.botId, "everything")
                }
                SettingDivider {}
                ChoiceRow {
                    Layout.fillWidth: true
                    label: qsTr("Só o que precisa de mim")
                    hint: qsTr("Avisa só aprovações, perguntas e falhas que esperam uma ação sua.")
                    chosen: root.level === "needs_me"
                    onClicked: Attention.setLevel(root.botId, "needs_me")
                }
            }

            SectionLabel {
                visible: root.channel !== ""
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: "No canal " + root.channel
            }
            SettingCard {
                visible: root.channel !== ""
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Repeater {
                    model: root.moments
                    ColumnLayout {
                        id: moment
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0
                        SettingDivider {
                            visible: moment.index > 0
                        }
                        ChoiceRow {
                            Layout.fillWidth: true
                            label: moment.modelData.label
                            hint: moment.modelData.hint
                            chosen: root.bot.notifyWhen === moment.modelData.id
                            onClicked: Bots.patch(root.botId, { notifyWhen: moment.modelData.id })
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                visible: root.channel !== ""
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad + 2
                Layout.rightMargin: Theme.pad
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: qsTr("Vale para o resultado das rotinas, quando o zabot roda com esse canal ligado.")
            }
            Item {
                Layout.preferredHeight: Theme.pad
            }
        }
    }
}
