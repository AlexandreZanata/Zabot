import QtQuick
import QtQuick.Controls
import Zabot

// Linha entre grupos de um `AppMenu`.
MenuSeparator {
    padding: 0
    topPadding: 5
    bottomPadding: 5
    contentItem: Rectangle {
        implicitHeight: 1
        color: Theme.border
    }
}
