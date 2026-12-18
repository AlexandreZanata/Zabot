import QtQuick
import Zabot

// Etiqueta curta de estado. `tone`: neutral, good, warn ou bad.
Rectangle {
    id: root
    property string text
    property string tone: "neutral"
    readonly property color ink: tone === "good" ? Theme.success : tone === "warn" ? Theme.warning
                                 : tone === "bad" ? Theme.danger : Theme.muted
    implicitWidth: label.implicitWidth + 16
    implicitHeight: 22
    radius: height / 2
    color: Qt.rgba(ink.r, ink.g, ink.b, 0.12)
    Text {
        textFormat: Text.PlainText
        id: label
        anchors.centerIn: parent
        text: root.text
        color: root.ink
        font.pixelSize: Theme.fontCaption
        font.weight: Font.Medium
    }
}
