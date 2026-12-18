import QtQuick
import Zabot

// Linha de estado sob a conversa: o avatar do bot com os pontos e a frase do que ele faz agora.
Row {
    id: root
    property var bot: ({})
    property string text: ""
    property bool waiting: false
    /// Começo do turno, em ms desde a época (0: não se sabe), e a ferramenta que roda agora
    /// (auditoria 8 item 5; DEC-160).
    property real since: 0
    property string tool: ""
    property real now: Date.now()

    // O relógio do turno anda de segundo em segundo só com a linha à vista.
    Timer {
        interval: 1000
        repeat: true
        running: root.visible && root.since > 0
        onTriggered: root.now = Date.now()
    }
    readonly property string elapsed: {
        if (root.since <= 0)
            return ""
        const seconds = Math.max(0, Math.floor((root.now - root.since) / 1000))
        const minutes = Math.floor(seconds / 60)
        const rest = seconds % 60
        return minutes + ":" + (rest < 10 ? "0" : "") + rest
    }

    spacing: 12
    height: 40

    // A última palavra fica mais clara, como nos avisos de progresso.
    readonly property int cut: text.lastIndexOf(" ")
    readonly property string head: cut < 0 ? "" : text.slice(0, cut + 1)
    readonly property string tail: cut < 0 ? text : text.slice(cut + 1)

    function escaped(value) {
        return value.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;")
    }

    Item {
        width: 36
        height: 40
        TypingDots {
            x: 12
            y: 0
            dot: 3
            color: root.waiting ? Theme.danger : Theme.unread
            running: !root.waiting
        }
        Avatar {
            y: 6
            size: 34
            icon: root.bot.icon || "flabot"
            color: root.bot.color || ""
            blinking: true
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 3
        textFormat: Text.StyledText
        // O texto vem do agente: escapado antes de entrar na marcação (auditoria H9).
        text: "<font color=\"" + Theme.muted + "\">" + root.escaped(root.head) + "</font><font color=\"" + Theme.secondary + "\">" + root.escaped(root.tail) + "</font>"
        font.pixelSize: Theme.fontChat
        font.weight: Font.Medium
        Accessible.role: Accessible.StaticText
        Accessible.name: root.text + (root.tool !== "" ? ", " + root.tool : "")

        SequentialAnimation on opacity {
            running: root.visible && !root.waiting && !Theme.calm && !Theme.still
            onRunningChanged: if (!running) parent.opacity = 1
            loops: Animation.Infinite
            NumberAnimation {
                to: 0.55
                duration: 900
                easing.type: Easing.InOutSine
            }
            NumberAnimation {
                to: 1
                duration: 900
                easing.type: Easing.InOutSine
            }
        }
    }
    // Há quanto tempo e o que roda agora, discretos ao lado da frase.
    Text {
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 3
        visible: text !== ""
        width: Math.min(implicitWidth, 420)
        elide: Text.ElideRight
        textFormat: Text.PlainText
        text: [root.elapsed, root.tool].filter(part => part !== "").join(" · ")
        color: Theme.faint
        font.pixelSize: Theme.fontSmall
    }
}
