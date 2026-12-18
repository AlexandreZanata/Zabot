import QtQuick
import QtQuick.Controls
import Zabot

// Interruptor em pílula (DEC-229). Ligado: trilho claro (cor do texto) com o botão redondo escuro
// à direita; desligado: trilho escuro com o botão claro à esquerda. A troca é curta e some com o
// movimento reduzido. Mesma interface do `Switch`: `checked`, `toggled()` e `clicked()`.
AbstractButton {
    id: root
    checkable: true
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    implicitWidth: 40
    implicitHeight: 22
    padding: 0
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: checked

    background: Rectangle {
        id: track
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.text : Theme.raised
        border.width: root.checked ? 0 : 1
        border.color: root.visualFocus ? Theme.muted : Theme.borderStrong
        opacity: root.enabled ? (root.hovered && !root.checked ? 0.92 : 1) : 0.45
        Behavior on color {
            ColorAnimation {
                duration: Theme.quick
            }
        }
    }
    contentItem: Item {
        Rectangle {
            id: knob
            readonly property int inset: 3
            width: root.height - 2 * inset
            height: width
            radius: width / 2
            y: inset
            x: root.checked ? root.width - width - inset : inset
            color: root.checked ? Theme.bg : Theme.text
            opacity: root.enabled ? 1 : 0.6
            Behavior on x {
                NumberAnimation {
                    duration: Theme.quick
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on color {
                ColorAnimation {
                    duration: Theme.quick
                }
            }
        }
    }
}
