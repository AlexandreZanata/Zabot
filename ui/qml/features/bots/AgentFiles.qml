import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Arquivos que o agente devolveu numa resposta (DEC-173): um cartão por arquivo, com abrir e
// salvar como. Sem hash, o arquivo ainda está sendo gravado.
Flow {
    id: root
    /// `[{name, sha256, size, ready, image}]`.
    property var files: []
    signal open(string sha256, string name)
    signal save(string sha256, string name)

    visible: files.length > 0
    spacing: 6

    Repeater {
        model: root.files
        Rectangle {
            id: card
            required property var modelData
            width: Math.min(300, cardRow.implicitWidth + 20)
            height: 56
            radius: Theme.radiusLarge
            color: Theme.raised
            border.width: 1
            border.color: Theme.border
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTr("Arquivo %1").arg(card.modelData.name)

            RowLayout {
                id: cardRow
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 6
                spacing: 10
                Rectangle {
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 34
                    radius: 8
                    color: Theme.hover
                    Icon {
                        anchors.centerIn: parent
                        name: "file"
                        size: 18
                        color: Theme.muted
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.maximumWidth: 160
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        text: card.modelData.name
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.Medium
                        elide: Text.ElideMiddle
                    }
                    Text {
                        text: card.modelData.ready ? card.modelData.size : qsTr("Preparando…")
                        textFormat: Text.PlainText
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                }
                IconButton {
                    enabled: card.modelData.ready
                    implicitWidth: 28
                    implicitHeight: 28
                    iconSize: 14
                    iconName: "external"
                    tip: qsTr("Abrir")
                    onClicked: root.open(card.modelData.sha256, card.modelData.name)
                }
                IconButton {
                    enabled: card.modelData.ready
                    implicitWidth: 28
                    implicitHeight: 28
                    iconSize: 14
                    iconName: "folder"
                    tip: qsTr("Salvar como…")
                    onClicked: root.save(card.modelData.sha256, card.modelData.name)
                }
            }
        }
    }
}
