import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Atividade (auditoria de 2026-12-04, seção 8 item 7; DEC-160): tudo o que os agentes fazem agora,
// numa lista só: conversas com turno em andamento e rotinas rodando, com o que cada um faz, há
// quanto tempo e se espera o dono. Abrir leva à conversa (ou às rotinas do agente); parar
// interrompe.
Item {
    id: root
    /// Abrir a conversa `topic` do agente `bot`.
    signal openTopic(string bot, string topic)
    /// Abrir as rotinas do agente.
    signal openRoutines(string bot)

    property real now: Date.now()
    Timer {
        interval: 1000
        repeat: true
        running: root.visible && Activity.items.count > 0
        onTriggered: root.now = Date.now()
    }
    onVisibleChanged: {
        if (visible)
            Activity.refresh()
    }

    function elapsed(since) {
        if (since <= 0)
            return ""
        const seconds = Math.max(0, Math.floor((root.now - since) / 1000))
        const hours = Math.floor(seconds / 3600)
        const minutes = Math.floor((seconds % 3600) / 60)
        const rest = seconds % 60
        return (hours > 0 ? hours + ":" + (minutes < 10 ? "0" : "") : "") + minutes + ":" + (rest < 10 ? "0" : "") + rest
    }
    function activityText(kind, activity) {
        if (kind === "routine") {
            return activity === "needs_attention" ? qsTr("Rotina esperando você")
                 : activity === "running" ? qsTr("Rotina rodando")
                 : qsTr("Rotina na fila")
        }
        switch (activity) {
        case "opening": return qsTr("Abrindo o agente")
        case "thinking": return qsTr("Pensando")
        case "writing": return qsTr("Escrevendo")
        case "working": return qsTr("Trabalhando")
        case "awaiting_answer": return qsTr("Esperando sua resposta")
        case "awaiting_approval": return qsTr("Esperando sua aprovação")
        }
        return ""
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 32
        spacing: Theme.pad

        PageHeader {
            Layout.fillWidth: true
            heading: qsTr("Atividade")
            subtitle: Activity.items.count === 0
                      ? qsTr("Nenhum agente trabalhando agora.")
                      : qsTr("%1 trabalhando, %2 esperando você").arg(Activity.working).arg(Activity.waiting)
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.gap
            model: Activity.items
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Atividade dos agentes")

            delegate: Rectangle {
                id: row
                required property string kind
                required property string bot
                required property string botName
                required property string botColor
                required property string botIcon
                required property string topic
                required property string title
                required property string activity
                required property bool waiting
                required property double since
                required property string tool
                required property string run

                width: ListView.view.width
                implicitHeight: content.implicitHeight + 24
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: row.waiting ? Theme.warning : Theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: row.botName + ", " + row.title + ": " + root.activityText(row.kind, row.activity)

                RowLayout {
                    id: content
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: Theme.pad
                    Avatar {
                        size: 34
                        icon: row.botIcon || "flabot"
                        color: row.botColor
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: row.botName + " · " + (row.title !== "" ? row.title : qsTr("Conversa"))
                            color: Theme.text
                            font.pixelSize: Theme.fontChat
                            font.weight: Font.Medium
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: [root.activityText(row.kind, row.activity), root.elapsed(row.since), row.tool]
                                  .filter(part => part !== "").join(" · ")
                            color: row.waiting ? Theme.warning : Theme.muted
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    AppButton {
                        text: qsTr("Abrir")
                        kind: "ghost"
                        Accessible.name: qsTr("Abrir: %1").arg(row.title)
                        onClicked: row.kind === "topic" ? root.openTopic(row.bot, row.topic) : root.openRoutines(row.bot)
                    }
                    AppButton {
                        text: qsTr("Parar")
                        kind: "secondary"
                        Accessible.name: qsTr("Parar: %1").arg(row.title)
                        onClicked: row.kind === "topic" ? Activity.stopTopic(row.topic) : Activity.stopRoutine(row.run)
                    }
                }
            }
        }
    }
}
