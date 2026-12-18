import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Confirmação antes de abrir um link de texto de terceiros (RN-UIQ-002, DEC-132): o domínio em
// destaque e o endereço inteiro, sem corte. O foco começa em "Cancelar"; `accepted(endereço)` só
// sai pelo botão "Abrir".
Popup {
    id: root
    property string address
    property string host
    signal accepted(string address)

    function ask(url, domain) {
        address = url
        host = domain
        open()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 48 : 520)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onOpened: cancelButton.forceActiveFocus()

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }
    contentItem: ColumnLayout {
        spacing: Theme.pad
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Abrir link no navegador?")
            color: Theme.text
            font.pixelSize: Theme.fontHeading
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("O link veio de um texto que o zabot não escreveu. Confira o domínio antes de abrir.")
            color: Theme.muted
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.host
            color: Theme.text
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            wrapMode: Text.WrapAnywhere
            Accessible.name: "Domínio: " + root.host
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: full.implicitHeight + 16
            radius: Theme.radius
            color: Theme.sheet
            border.width: 1
            border.color: Theme.border
            TextEdit {
                id: full
                anchors.fill: parent
                anchors.margins: 8
                text: root.address
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                color: Theme.secondary
                font.family: Theme.mono
                font.pixelSize: Theme.fontSmall
                Accessible.name: "Endereço completo: " + root.address
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            spacing: Theme.gap
            AppButton {
                text: qsTr("Copiar endereço")
                kind: "ghost"
                onClicked: Actions.copy(root.address)
            }
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                id: cancelButton
                text: qsTr("Cancelar")
                kind: "ghost"
                focus: true
                onClicked: root.close()
            }
            AppButton {
                text: qsTr("Abrir")
                kind: "primary"
                onClicked: {
                    root.close()
                    root.accepted(root.address)
                }
            }
        }
    }
}
