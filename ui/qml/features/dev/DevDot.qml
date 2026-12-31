import QtQuick
import Zabot

// The state of a session in a dot: grey ready, blue working, yellow waiting for the owner.
Rectangle {
    id: root
    property string status: "idle"
    readonly property bool working: status === "working" || status === "preparing" || status === "delivering"
    implicitWidth: 8
    implicitHeight: 8
    radius: 4
    color: status === "waiting" || status === "held" ? Theme.warning : working ? Theme.accent : "transparent"
    border.width: color.a === 0 ? 1 : 0
    border.color: Theme.faint

    // Steps by Timer: a continuous animation would keep the whole window drawing (DEC-94).
    Timer {
        interval: 600
        repeat: true
        running: root.working && root.visible && !Theme.still
        onTriggered: root.opacity = root.opacity < 1 ? 1 : 0.35
        onRunningChanged: if (!running) root.opacity = 1
    }
}
