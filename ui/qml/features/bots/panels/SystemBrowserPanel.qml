import QtQuick
import QtQuick.Layouts
import Zabot

// Navegador sem Qt WebEngine (build sem o navegador interno, DEC-89): o endereço abre no navegador
// do sistema, depois de o dono confirmar.
Item {
    id: root
    property string title: ""
    property string pending: ""

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.pad

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Digite um endereço. Ele abre no navegador do sistema, fora do zabot.")
            color: Theme.muted
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSmall
        }
        RowLayout {
            Layout.fillWidth: true
            AppTextField {
                id: address
                Layout.fillWidth: true
                placeholderText: qsTr("https://...")
                onAccepted: go.clicked()
            }
            AppButton {
                id: go
                text: qsTr("Ir")
                kind: "primary"
                enabled: address.text.trim() !== ""
                onClicked: {
                    root.pending = Actions.webAddress(address.text)
                    invalid.visible = root.pending === ""
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            id: invalid
            visible: false
            text: qsTr("Endereço inválido: use http ou https.")
            color: Theme.danger
            font.pixelSize: Theme.fontSmall
        }
        Rectangle {
            Layout.fillWidth: true
            visible: root.pending !== ""
            implicitHeight: confirm.implicitHeight + 2 * Theme.pad
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            ColumnLayout {
                id: confirm
                anchors.fill: parent
                anchors.margins: Theme.pad
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Abrir no navegador do sistema?")
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                }
                Text {
                    Layout.fillWidth: true
                    text: root.pending
                    textFormat: Text.PlainText
                    color: Theme.muted
                    wrapMode: Text.WrapAnywhere
                    font.pixelSize: Theme.fontSmall
                }
                RowLayout {
                    Item {
                        Layout.fillWidth: true
                    }
                    AppButton {
                        text: qsTr("Cancelar")
                        kind: "ghost"
                        onClicked: root.pending = ""
                    }
                    AppButton {
                        text: qsTr("Abrir")
                        kind: "primary"
                        iconName: "external"
                        onClicked: {
                            Actions.openWeb(root.pending)
                            root.pending = ""
                        }
                    }
                }
            }
        }
        Item {
            Layout.fillHeight: true
        }
    }
}
