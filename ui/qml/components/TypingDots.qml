import QtQuick
import Zabot

// Três pontos que pulsam em sequência: o bot está trabalhando.
Row {
    id: root
    property color color: Theme.muted
    property int dot: 4
    property bool running: true
    /// Ponto aceso no modo calmo (DEC-94): passos por `Timer` em vez de animação contínua.
    property int step: 0
    spacing: Math.max(2, dot / 2)

    Timer {
        interval: 320
        repeat: true
        running: root.running && root.visible && Theme.calm && !Theme.still
        onTriggered: root.step = (root.step + 1) % 3
    }

    Repeater {
        model: 3
        Rectangle {
            id: point
            required property int index
            width: root.dot
            height: root.dot
            radius: root.dot / 2
            color: root.color
            // Movimento reduzido (DEC-163): os pontos ficam acesos, parados.
            opacity: Theme.still && root.running ? 0.8 : 0.35
            // No modo calmo, o ponto do passo acende inteiro (sem animação).
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: root.color
                visible: Theme.calm && root.running && root.step === point.index
            }

            SequentialAnimation on opacity {
                running: root.running && root.visible && !Theme.calm && !Theme.still
                onRunningChanged: if (!running) point.opacity = Theme.still && root.running ? 0.8 : 0.35
                loops: Animation.Infinite
                PauseAnimation {
                    duration: point.index * 160
                }
                NumberAnimation {
                    to: 1
                    duration: 260
                }
                NumberAnimation {
                    to: 0.35
                    duration: 260
                }
                PauseAnimation {
                    duration: (2 - point.index) * 160 + 200
                }
            }
        }
    }
}
