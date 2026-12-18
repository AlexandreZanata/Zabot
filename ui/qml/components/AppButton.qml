import QtQuick
import QtQuick.Controls
import Zabot

// Botão de texto em pílula. `kind`: primary (claro), secondary, ghost, accent ou danger.
Button {
    id: root
    property string kind: "secondary"
    property string iconName: ""

    hoverEnabled: true
    implicitHeight: 38
    leftPadding: 18
    rightPadding: 18
    font.pixelSize: Theme.fontChat
    font.weight: Font.DemiBold

    readonly property color fill: {
        if (!enabled)
            return kind === "ghost" ? "transparent" : Theme.hover
        switch (kind) {
        case "primary":
            return down ? Theme.primaryDown : hovered ? Theme.primaryHover : Theme.primary
        case "accent":
            return down ? Qt.darker(Theme.accent, 1.2) : hovered ? Qt.lighter(Theme.accent, 1.12) : Theme.accent
        case "danger":
            return down ? Qt.darker(Theme.danger, 1.2) : hovered ? Qt.lighter(Theme.danger, 1.1) : Theme.danger
        case "ghost":
            return down ? Theme.pressed : hovered ? Theme.raised : "transparent"
        default:
            return down ? Theme.pressed : hovered ? Theme.hover : Theme.sheet
        }
    }
    readonly property color ink: !enabled ? Theme.faint
                                          : kind === "primary" ? Theme.primaryText
                                          : (kind === "accent" || kind === "danger") ? Theme.accentText : Theme.text

    background: Rectangle {
        radius: height / 2
        color: root.fill
        border.width: root.visualFocus ? 1 : 0
        border.color: Theme.muted
    }
    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6
            Icon {
                visible: root.iconName !== ""
                name: root.iconName
                size: 16
                color: root.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                textFormat: Text.PlainText
                text: root.text
                font: root.font
                color: root.ink
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
