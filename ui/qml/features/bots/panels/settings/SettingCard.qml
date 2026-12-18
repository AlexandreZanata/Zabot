import QtQuick
import QtQuick.Layouts
import Zabot

// Cartão que agrupa linhas de configuração.
Rectangle {
    default property alias rows: column.data
    Layout.fillWidth: true
    implicitHeight: column.implicitHeight + 8
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: Theme.border

    ColumnLayout {
        id: column
        x: 4
        y: 4
        width: parent.width - 8
        spacing: 0
    }
}