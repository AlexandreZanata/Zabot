import QtQuick
import QtQuick.Controls
import Zabot

// Seleção sobre uma lista de `{id, name, description?}`. `current` é o id escolhido; `emptyText`,
// quando dado, entra como primeira opção (id vazio).
ComboBox {
    id: root
    property var items: []
    property string current: ""
    property string emptyText: ""
    signal picked(string id)

    readonly property var entries: emptyText === "" ? items : [{ id: "", name: emptyText }].concat(items)

    model: entries
    textRole: "name"
    valueRole: "id"
    implicitHeight: 38
    font.pixelSize: Theme.fontBody
    hoverEnabled: true

    function sync() {
        let found = -1
        for (let i = 0; i < entries.length; ++i) {
            if (entries[i].id === current)
                found = i
        }
        currentIndex = found >= 0 ? found : (entries.length > 0 ? 0 : -1)
    }
    onEntriesChanged: sync()
    onCurrentChanged: sync()
    Component.onCompleted: sync()
    onActivated: index => {
        current = entries[index].id
        picked(current)
    }

    background: Rectangle {
        radius: Theme.radiusSmall
        color: root.hovered ? Theme.raised : Theme.surface
        border.width: 1
        border.color: root.activeFocus || root.popup.visible ? Theme.accent : Theme.border
    }
    contentItem: Text {
        leftPadding: 12
        rightPadding: 28
        text: qsTranslate("zabot", root.displayText)
        font: root.font
        color: root.enabled ? Theme.text : Theme.faint
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    indicator: Icon {
        x: root.width - width - 10
        y: (root.height - height) / 2
        name: "back"
        rotation: -90
        size: 14
        color: Theme.muted
    }
    delegate: ItemDelegate {
        id: entry
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : 200
        hoverEnabled: true
        highlighted: root.highlightedIndex === index
        contentItem: Column {
            spacing: 2
            Text {
                textFormat: Text.PlainText
                // Rótulos fixos vêm marcados no contexto "zabot" (DEC-164); nome de dado volta igual.
                text: qsTranslate("zabot", entry.modelData.name)
                color: Theme.text
                font.pixelSize: Theme.fontBody
                elide: Text.ElideRight
                width: parent.width
            }
            Text {
                textFormat: Text.PlainText
                visible: text !== ""
                text: entry.modelData.description || ""
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
                width: parent.width
            }
        }
        background: Rectangle {
            color: entry.highlighted ? Theme.hover : "transparent"
            radius: Theme.radiusSmall
        }
    }
    popup: Popup {
        y: root.height + 4
        width: root.width
        implicitHeight: Math.min(contentItem.implicitHeight + 8, 320)
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderStrong
        }
    }
}
