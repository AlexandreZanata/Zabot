import QtQuick
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// One part of the work that the orchestrator gave to another model. A click opens the summary.
Rectangle {
    id: root
    property var task: ({})
    property bool open: false
    readonly property string more: task.error || task.summary || ""
    implicitHeight: column.implicitHeight + 14
    radius: Theme.radiusSmall
    color: Theme.surface
    border.width: 1
    border.color: Theme.border

    TapHandler {
        enabled: root.more !== ""
        onTapped: root.open = !root.open
    }
    ColumnLayout {
        id: column
        x: 10
        y: 7
        width: parent.width - 20
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            DevDot {
                status: root.task.substatus === "waiting_folder" ? "waiting" : root.task.status === "working" ? "working" : "idle"
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.task.title || ""
                color: Theme.text
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
            Text {
                textFormat: Text.PlainText
                text: (Labels.roleNames[root.task.role] || root.task.role || "") + " · " + (root.task.agent || "")
                color: Theme.faint
                font.pixelSize: Theme.fontCaption
            }
            Chip {
                text: Labels.taskState(root.task)
                tone: root.task.status === "failed" ? "bad" : root.task.status === "completed" ? "good" : "neutral"
            }
        }
        Text {
            Layout.fillWidth: true
            visible: root.open
            textFormat: Text.PlainText
            text: root.more
            color: root.task.error ? Theme.danger : Theme.muted
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
    }
}
