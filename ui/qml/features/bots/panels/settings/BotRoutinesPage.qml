import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "../../../routines/RoutineLabels.js" as Labels

// As rotinas do agente aberto: o que ele faz sozinho, numa agenda, com tudo o que é dele
// (instruções, memórias, habilidades, apps liberados, permissões e pasta de trabalho).
Item {
    id: root
    property string title: "Rotinas"
    property string botId: ""
    readonly property var bot: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property var rows: {
        Routines.revision
        Bots.revision
        return Routines.forBot(botId)
    }

    function open(routineId, creating) {
        StackView.view.push(routinePage, { botId: botId, routineId: routineId, creating: creating })
    }

    Component {
        id: routinePage
        BotRoutinePage {}
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.gap

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: qsTr("O que este agente faz sozinho, numa agenda. Cada execução roda como ele: com as instruções, as memórias, as habilidades, os apps liberados, as permissões e a pasta de trabalho dele.")
        }
        Text {
            textFormat: Text.PlainText
            visible: !Routines.live
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            font.pixelSize: Theme.fontSmall
            text: qsTr("Outro zabot está rodando as rotinas deste computador. Aqui dá para editar; rodar agora, só por lá.")
        }
        Text {
            textFormat: Text.PlainText
            visible: root.bot.status === "disabled" || root.bot.status === "paused"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.warning
            font.pixelSize: Theme.fontSmall
            text: root.bot.status === "paused" ? "As rotinas deste agente estão em pausa (" + (root.bot.reason || "") + "). Retome em Regras › Avançado."
                                               : "As rotinas deste agente estão desligadas. Ligue em Regras › Avançado."
        }
        AppButton {
            Layout.fillWidth: true
            text: qsTr("Nova rotina")
            iconName: "plus"
            kind: "primary"
            onClicked: root.open("", true)
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: root.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: item
                required property var modelData
                width: ListView.view.width
                implicitHeight: body.implicitHeight + 2 * Theme.pad
                leftPadding: Theme.pad + 2
                rightPadding: Theme.gap
                hoverEnabled: true
                Accessible.name: modelData.name
                onClicked: root.open(modelData.id, false)
                background: Rectangle {
                    radius: Theme.radius
                    color: item.hovered ? Theme.raised : Theme.surface
                    border.width: 1
                    border.color: Theme.border
                }
                contentItem: RowLayout {
                    spacing: Theme.gap
                    ColumnLayout {
                        id: body
                        Layout.fillWidth: true
                        spacing: 3
                        opacity: item.modelData.enabled ? 1 : 0.6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.gap
                            Text {
                                Layout.fillWidth: true
                                text: item.modelData.name
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.pixelSize: Theme.fontChat
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Chip {
                                visible: item.modelData.running
                                tone: "warn"
                                text: qsTr("rodando")
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: item.modelData.scheduleText
                            textFormat: Text.PlainText
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: !item.modelData.enabled ? "Desligada"
                                : item.modelData.next !== "" ? "Próxima: " + item.modelData.next
                                : item.modelData.last !== "" ? Labels.state(item.modelData.lastState) + " · " + item.modelData.last
                                : ""
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    IconButton {
                        iconName: "send"
                        iconSize: 16
                        tip: !Routines.live ? "Outro zabot roda as rotinas" : item.modelData.running ? "Já está rodando" : "Rodar agora"
                        enabled: Routines.live && !item.modelData.running
                        onClicked: Routines.runNow(root.botId, item.modelData.id)
                    }
                    // A linha que roda a rotina de um script e espera o fim (DEC-194).
                    IconButton {
                        iconName: "terminal"
                        iconSize: 16
                        tip: qsTr("Copiar comando para scripts")
                        onClicked: Routines.copyRunCommand(root.botId, item.modelData.id)
                    }
                    Switch {
                        checked: item.modelData.enabled
                        Accessible.name: qsTr("Rotina ativa")
                        onToggled: Routines.setEnabled(root.botId, item.modelData.id, checked)
                    }
                }
            }
            Column {
                anchors.centerIn: parent
                width: parent.width - 2 * Theme.padLarge
                visible: list.count === 0
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Nenhuma rotina ainda.")
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Crie uma aqui, ou peça na conversa com este agente: “todo dia às 9h, resuma meus e-mails”.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
            }
        }
    }
}
