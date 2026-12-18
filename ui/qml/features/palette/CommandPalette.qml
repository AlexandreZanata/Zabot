import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Paleta de comandos (Ctrl+K; auditoria de 2026-12-04, seção 8 item 16; DEC-165): abrir um
// agente, ir a uma área ou rodar uma ação pelo teclado. Só QML: os comandos saem dos dados que a
// janela já tem. A comparação ignora acentos e maiúsculas.
Popup {
    id: root
    /// Ações da janela: `[{key, title, hint}]`.
    property var actions: []
    /// Um comando foi escolhido: `kind` é `bot` ou `action`; `key` o agente ou a ação.
    signal run(string kind, string key)

    function start() {
        open()
        field.text = ""
        field.forceActiveFocus()
        refresh()
    }

    function folded(text) {
        return String(text || "").normalize("NFD").replace(/[̀-ͯ]/g, "").toLowerCase()
    }

    property var items: []
    function refresh() {
        const query = folded(field.text.trim())
        const out = []
        for (const a of root.actions) {
            if (query === "" || folded(a.title).indexOf(query) >= 0)
                out.push({ kind: "action", key: a.key, title: a.title, hint: a.hint || "", icon: a.icon || "spark", color: "" })
        }
        const bots = Bots.everyone()
        for (const b of bots) {
            if (query === "" || folded(b.name).indexOf(query) >= 0 || folded(b.title).indexOf(query) >= 0)
                out.push({ kind: "bot", key: b.botId, title: b.name, hint: b.title || "", icon: b.icon || "flabot", color: b.color || "" })
        }
        // Com texto, os agentes que casam vêm antes das ações; sem texto, as ações primeiro.
        if (query !== "")
            out.sort((x, y) => (x.kind === "bot" ? 0 : 1) - (y.kind === "bot" ? 0 : 1))
        items = out.slice(0, 60)
        list.currentIndex = 0
    }
    function choose(row) {
        if (row < 0 || row >= items.length)
            return
        const item = items[row]
        close()
        root.run(item.kind, item.key)
    }

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(parent.height * 0.12)
    width: Math.min(600, parent.width - 48)
    height: Math.min(480, parent.height * 0.7)
    modal: true
    focus: true
    padding: Theme.pad
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Paleta de comandos")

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
        spacing: Theme.gap
        AppTextField {
            id: field
            Layout.fillWidth: true
            placeholderText: qsTr("Abrir um agente ou rodar um comando")
            Accessible.name: placeholderText
            onTextChanged: root.refresh()
            Keys.onDownPressed: list.currentIndex = Math.min(list.currentIndex + 1, list.count - 1)
            Keys.onUpPressed: list.currentIndex = Math.max(list.currentIndex - 1, 0)
            Keys.onReturnPressed: root.choose(list.currentIndex)
            Keys.onEnterPressed: root.choose(list.currentIndex)
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.items
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            delegate: ItemDelegate {
                id: entry
                required property int index
                required property var modelData
                width: ListView.view.width
                implicitHeight: 44
                highlighted: ListView.isCurrentItem
                hoverEnabled: true
                Accessible.name: entry.modelData.title
                onClicked: root.choose(entry.index)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: entry.highlighted || entry.hovered ? Theme.surface : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 10
                    Avatar {
                        visible: entry.modelData.kind === "bot"
                        size: 26
                        icon: entry.modelData.icon
                        color: entry.modelData.color
                    }
                    Icon {
                        visible: entry.modelData.kind !== "bot"
                        Layout.leftMargin: 4
                        name: entry.modelData.icon
                        size: 18
                        color: Theme.muted
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        text: entry.modelData.title
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                    }
                    Text {
                        Layout.maximumWidth: 220
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        text: entry.modelData.hint
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                    }
                }
            }
        }
    }
}
