import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Item de menu: ícone opcional, texto, uma nota discreta e a marca de escolhido.
MenuItem {
    id: root
    property string iconName
    property string hint
    property bool chosen: false
    hoverEnabled: true
    implicitHeight: 40

    contentItem: RowLayout {
        spacing: 10
        Icon {
            visible: root.iconName !== ""
            Layout.leftMargin: 6
            name: root.iconName
            size: 18
            color: root.enabled ? Theme.muted : Theme.faint
        }
        Text {
            textFormat: Text.PlainText
            Layout.leftMargin: root.iconName === "" ? 8 : 0
            text: root.text
            color: root.enabled ? Theme.text : Theme.faint
            font.pixelSize: Theme.fontTitle
            font.weight: Font.Medium
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.hint
            color: Theme.faint
            font.pixelSize: Theme.fontSmall
            elide: Text.ElideRight
        }
        Icon {
            visible: root.chosen
            Layout.rightMargin: 6
            name: "check"
            size: 16
            color: Theme.text
        }
    }
    background: Rectangle {
        radius: Theme.radius
        color: (root.highlighted || root.chosen) && root.enabled ? Theme.surface : "transparent"
    }
}
