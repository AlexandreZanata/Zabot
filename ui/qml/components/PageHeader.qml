import QtQuick
import QtQuick.Layouts
import Zabot

// Título e subtítulo de uma página de área (Loja, Rotinas, Configurações); à direita, ações.
RowLayout {
    id: root
    property string heading
    property string subtitle
    default property alias actions: slot.data
    spacing: Theme.pad

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.heading
            color: Theme.text
            font.pixelSize: Theme.fontDisplay
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: text !== ""
            text: root.subtitle
            color: Theme.muted
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
    }
    RowLayout {
        id: slot
        spacing: Theme.gap
    }
}
