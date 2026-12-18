import QtQuick
import Zabot

// Avisos curtos no rodapé da janela, empilhados (DEC-133). `show(texto, tipo)` acrescenta um aviso
// por alguns segundos; `tipo` é `error` (padrão, para os `failed` dos modelos), `warning`,
// `success` ou `info`, e muda a cor da borda e do marcador. Um aviso igual ao último não repete;
// no máximo quatro ficam à vista. Clique fecha. Um erro pode ganhar um botão de ação (DEC-277):
// `actionFor(texto)` devolve `{ text, name, payload }` ou nulo, e o clique emite
// `actionTriggered(name, payload)`.
Column {
    id: root
    property int maxShown: 4
    property var actionFor: null

    signal actionTriggered(string name, string payload)

    function show(text, kind) {
        const tone = kind || "error"
        if (items.count > 0) {
            const last = items.get(items.count - 1)
            if (last.message === text && last.kind === tone) {
                items.setProperty(items.count - 1, "stamp", Date.now())
                return
            }
        }
        const action = tone === "error" && root.actionFor ? root.actionFor(text) : null
        items.append({ message: text, kind: tone, stamp: Date.now(),
                       actionText: action ? action.text : "",
                       actionName: action ? action.name : "",
                       payload: action ? action.payload : "" })
        while (items.count > root.maxShown)
            items.remove(0)
    }

    function tone(kind) {
        switch (kind) {
        case "success":
            return Theme.success
        case "warning":
            return Theme.warning
        case "error":
            return Theme.danger
        default:
            return Theme.borderStrong
        }
    }

    width: Math.min(560, parent ? parent.width - 48 : 480)
    spacing: 8
    z: 100

    ListModel {
        id: items
    }

    Repeater {
        model: items
        delegate: Rectangle {
            id: entry
            required property int index
            required property string message
            required property string kind
            required property double stamp
            required property string actionText
            required property string actionName
            required property string payload
            anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
            width: Math.min(row.implicitWidth + 32, root.width)
            height: Math.max(label.implicitHeight, action.visible ? action.implicitHeight : 0) + 20
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: root.tone(entry.kind)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: entry.message

            MouseArea {
                anchors.fill: parent
                onClicked: items.remove(entry.index)
            }

            Row {
                id: row
                anchors.verticalCenter: parent.verticalCenter
                x: 16
                spacing: 10
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8
                    height: 8
                    radius: 4
                    color: entry.kind === "info" ? Theme.muted : root.tone(entry.kind)
                }
                Text {
                    id: label
                    textFormat: Text.PlainText
                    width: Math.min(implicitWidth,
                                    root.width - 58 - (action.visible ? action.implicitWidth + 10 : 0))
                    text: entry.message
                    color: Theme.text
                    wrapMode: Text.Wrap
                    font.pixelSize: Theme.fontBody
                }
                AppButton {
                    id: action
                    anchors.verticalCenter: parent.verticalCenter
                    visible: entry.actionText !== ""
                    text: entry.actionText
                    kind: "ghost"
                    onClicked: {
                        const name = entry.actionName
                        const payload = entry.payload
                        items.remove(entry.index)
                        root.actionTriggered(name, payload)
                    }
                }
            }
            // Erro fica mais tempo na tela, e mais ainda com ação; um aviso repetido renova o prazo.
            Timer {
                running: true
                interval: entry.actionText !== "" ? 20000 : entry.kind === "error" ? 8000 : 4500
                onTriggered: {
                    if (Date.now() - entry.stamp >= interval - 50)
                        items.remove(entry.index)
                    else
                        restart()
                }
            }
        }
    }
}
