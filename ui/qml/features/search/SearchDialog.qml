import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Busca em todas as conversas (Ctrl+Shift+F; auditoria de 2026-12-04, seção 8 item 15; DEC-162).
// A comparação roda fora da thread da janela (`Search`); cada letra nova descarta a busca
// anterior. Escolher um resultado abre o agente, o tópico e a mensagem.
Popup {
    id: root
    /// Abrir a mensagem `message` do tópico `topic` do agente `bot`.
    signal reveal(string bot, string topic, string message)

    function start(text) {
        open()
        field.text = text || ""
        field.forceActiveFocus()
        field.selectAll()
    }

    parent: Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round(parent.height * 0.12)
    width: Math.min(720, parent.width - 48)
    height: Math.min(560, parent.height * 0.76)
    modal: true
    focus: true
    padding: Theme.pad
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onClosed: Search.clear()
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Buscar em todas as conversas")

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }

    function choose(row) {
        if (row < 0 || row >= Search.results.count)
            return
        const hit = Search.results.get(row)
        close()
        root.reveal(hit.bot, hit.topic, hit.id)
    }

    contentItem: ColumnLayout {
        spacing: Theme.gap
        AppTextField {
            id: field
            Layout.fillWidth: true
            placeholderText: qsTr("Buscar em todas as conversas")
            Accessible.name: placeholderText
            onTextChanged: delay.restart()
            Keys.onDownPressed: results.currentIndex = Math.min(results.currentIndex + 1, results.count - 1)
            Keys.onUpPressed: results.currentIndex = Math.max(results.currentIndex - 1, 0)
            Keys.onReturnPressed: root.choose(results.currentIndex)
            Keys.onEnterPressed: root.choose(results.currentIndex)
        }
        Timer {
            id: delay
            interval: 180
            onTriggered: Search.search(field.text)
        }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: Search.searching ? qsTr("Buscando…")
                : field.text.trim() === "" ? qsTr("Digite para buscar nas mensagens de todos os agentes.")
                : Search.results.count === 0 ? qsTr("Nada encontrado.")
                : Search.truncated ? qsTr("Os %1 resultados mais recentes.").arg(Search.results.count)
                : (Search.results.count === 1 ? qsTr("1 resultado") : qsTr("%1 resultados").arg(Search.results.count))
        }
        ListView {
            id: results
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: Search.results
            currentIndex: 0
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            delegate: ItemDelegate {
                id: hit
                required property int index
                required property string botName
                required property string topicTitle
                required property string snippet
                required property string when
                width: ListView.view.width
                highlighted: ListView.isCurrentItem
                hoverEnabled: true
                Accessible.name: hit.botName + ", " + hit.topicTitle + ": " + hit.snippet
                onClicked: root.choose(hit.index)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: hit.highlighted || hit.hovered ? Theme.surface : "transparent"
                }
                contentItem: ColumnLayout {
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        text: hit.botName + (hit.topicTitle !== "" ? " · " + hit.topicTitle : "") + "  ·  " + hit.when
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        text: hit.snippet
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                }
            }
        }
    }
}
