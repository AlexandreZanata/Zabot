import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Confirmação de uma ação que não se desfaz com um clique. `ask(dados)` abre; `confirmed(dados)`
// devolve o que foi passado. Esc e o clique fora cancelam. O foco começa em "Cancelar"
// (DEC-132): Enter ou espaço logo depois de abrir nunca confirmam a ação destrutiva.
Popup {
    id: root
    property string heading
    property string message
    property string confirmText: "Confirmar"
    property string cancelText: "Cancelar"
    property bool destructive: false
    property var payload
    signal confirmed(var payload)

    function ask(data) {
        payload = data
        open()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(440, parent ? parent.width - 48 : 440)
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
            text: root.heading
            color: Theme.text
            font.pixelSize: Theme.fontHeading
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.message
            color: Theme.muted
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
            lineHeight: 1.25
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                id: cancelButton
                text: root.cancelText
                kind: "ghost"
                focus: true
                Accessible.name: root.cancelText
                onClicked: root.close()
            }
            AppButton {
                text: root.confirmText
                kind: root.destructive ? "danger" : "primary"
                Accessible.name: root.confirmText
                onClicked: {
                    root.close()
                    root.confirmed(root.payload)
                }
            }
        }
    }
}
