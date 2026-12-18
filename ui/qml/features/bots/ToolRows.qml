import QtQuick
import QtQuick.Layouts
import Zabot

// As ferramentas que o agente usou num turno (auditoria de 2026-12-04, seção 8 item 6; DEC-160):
// recolhidas numa linha ("3 ferramentas · a última"), abrem com um clique na lista de chamadas
// com o estado de cada uma. O título vem do agente: texto puro, nunca marcação.
Column {
    id: root
    /// `[{id, title, status}]`.
    property var calls: []
    /// Começa aberta (o turno em andamento mostra o que roda agora).
    property bool expanded: false
    spacing: 4

    readonly property int failedCount: calls.filter(c => c.status === "failed").length

    function mark(status) {
        return status === "completed" ? "✓" : status === "failed" ? "✕" : "…"
    }

    Text {
        id: summary
        width: parent.width
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Theme.muted
        font.pixelSize: Theme.fontSmall
        text: (root.expanded ? "▾ " : "▸ ")
              + (root.calls.length === 1 ? qsTr("1 ferramenta") : qsTr("%1 ferramentas").arg(root.calls.length))
              + (root.failedCount > 0 ? " · " + qsTr("%1 com falha").arg(root.failedCount) : "")
              + (!root.expanded && root.calls.length > 0 ? " · " + root.calls[root.calls.length - 1].title : "")
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: root.expanded = !root.expanded
        TapHandler {
            onTapped: root.expanded = !root.expanded
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    Repeater {
        model: root.expanded ? root.calls : []
        delegate: Text {
            required property var modelData
            width: root.width
            leftPadding: 14
            textFormat: Text.PlainText
            elide: Text.ElideRight
            text: root.mark(modelData.status) + "  " + modelData.title
            color: modelData.status === "failed" ? Theme.danger : Theme.faint
            font.pixelSize: Theme.fontSmall
            font.family: Theme.mono
        }
    }
}
