import QtQuick
import Zabot

// Citação e alerta do GitHub (`> [!NOTE]`): barra colorida, nome do alerta e o texto.
Item {
    id: root
    property var block: ({})
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    signal linkActivated(string link)

    readonly property var tones: ({
        note: Theme.unread, tip: Theme.success, important: Theme.accent,
        warning: Theme.warning, caution: Theme.danger
    })
    readonly property var names: ({
        note: "Nota", tip: "Dica", important: "Importante", warning: "Atenção", caution: "Cuidado"
    })
    readonly property string callout: block.callout || ""

    implicitWidth: body.implicitWidth + 16
    implicitHeight: body.implicitHeight

    Rectangle {
        width: 3
        height: parent.height
        radius: 2
        color: root.callout !== "" ? root.tones[root.callout] : Theme.borderStrong
    }
    Column {
        id: body
        x: 16
        width: parent.width - 16
        spacing: 4
        Text {
            visible: root.callout !== ""
            text: root.names[root.callout] || ""
            color: root.tones[root.callout] || Theme.muted
            font.pixelSize: Theme.fontSmall
            font.weight: Font.Bold
        }
        TextEdit {
            width: parent.width
            text: root.block.html || ""
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            readOnly: true
            selectByMouse: true
            color: root.callout !== "" ? root.textColor : Theme.secondary
            selectionColor: Theme.accent
            selectedTextColor: Theme.accentText
            palette.link: Theme.unread
            font.pixelSize: root.fontSize
            onLinkActivated: link => root.linkActivated(link)
        }
    }
}
