import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Botão das mensagens fixadas da conversa à mostra (DEC-175): abre a lista; clicar numa mensagem
// rola a conversa até ela, e o alfinete de cada linha a desafixa.
IconButton {
    id: root
    iconName: "pin"
    tip: Chat.pinned.length > 0 ? qsTr("Mensagens fixadas (%1)").arg(Chat.pinned.length)
                                : qsTr("Mensagens fixadas")
    active: panel.opened
    onClicked: panel.opened ? panel.close() : panel.open()

    // Quantas: um ponto discreto quando há alguma.
    Rectangle {
        visible: Chat.pinned.length > 0
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 5
        width: 7
        height: 7
        radius: 3.5
        color: Theme.accent
    }

    Popup {
        id: panel
        width: 380
        padding: 0
        x: root.width - width
        y: root.height + 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        background: Rectangle {
            radius: 12
            color: Theme.raised
            border.color: Theme.border
        }

        contentItem: ColumnLayout {
            spacing: 0

            Text {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.bottomMargin: 8
                textFormat: Text.PlainText
                text: qsTr("Mensagens fixadas")
                color: Theme.secondary
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
            }

            // Vazio: como fixar.
            ColumnLayout {
                visible: Chat.pinned.length === 0
                Layout.fillWidth: true
                Layout.topMargin: 18
                Layout.bottomMargin: 28
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                spacing: 10
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    width: 40
                    height: 40
                    radius: 20
                    color: Theme.hover
                    Icon {
                        anchors.centerIn: parent
                        name: "pin"
                        size: 18
                        color: Theme.muted
                    }
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: qsTr("Nenhuma mensagem fixada")
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Clique com o botão direito numa mensagem (ou em ⋯) e escolha Fixar para mantê-la aqui.")
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
            }

            ListView {
                id: pins
                visible: Chat.pinned.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 420)
                Layout.bottomMargin: 8
                clip: true
                model: Chat.pinned
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                delegate: AbstractButton {
                    id: pinRow
                    required property var modelData
                    width: pins.width
                    implicitHeight: rowLayout.implicitHeight + 16
                    hoverEnabled: true
                    Accessible.name: modelData.text
                    onClicked: {
                        panel.close()
                        Chat.reveal(modelData.messageId)
                    }
                    background: Rectangle {
                        color: pinRow.hovered ? Theme.hover : "transparent"
                    }
                    contentItem: RowLayout {
                        id: rowLayout
                        spacing: 10
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 16
                            spacing: 2
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: (pinRow.modelData.kind === "owner" ? qsTr("Você") : qsTr("Agente"))
                                      + (pinRow.modelData.time !== "" ? " · " + pinRow.modelData.time : "")
                                color: Theme.muted
                                font.pixelSize: Theme.fontSmall
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: Markdown.plainText(pinRow.modelData.text)
                                color: Theme.text
                                font.pixelSize: Theme.fontBody
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                            }
                        }
                        IconButton {
                            Layout.rightMargin: 8
                            Layout.alignment: Qt.AlignTop
                            implicitWidth: 28
                            implicitHeight: 28
                            iconSize: 14
                            iconName: "close"
                            tip: qsTr("Desafixar")
                            onClicked: Chat.pin(pinRow.modelData.messageId, false)
                        }
                    }
                }
            }
        }
    }
}
