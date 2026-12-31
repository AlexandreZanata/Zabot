import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// One row of a session's conversation: the owner, the agents, a notice, or the text that is arriving.
Item {
    id: root
    required property string kind
    required property string text
    required property var details
    required property double time
    readonly property bool owner: kind === "owner"
    readonly property bool agent: kind === "agent" || kind === "live"
    readonly property bool notice: kind === "notice" || kind === "error"

    implicitHeight: body.implicitHeight + (kind === "live" ? 10 : 18)

    Column {
        id: body
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(860, parent.width - 40)
        spacing: 8

        Rectangle {
            visible: root.owner
            anchors.right: parent.right
            width: Math.min(parent.width * 0.85, ownerText.implicitWidth + 32)
            height: visible ? ownerText.implicitHeight + 22 : 0
            radius: Theme.radiusLarge
            color: Theme.ownerBubble
            TextEdit {
                id: ownerText
                x: 16
                y: 11
                width: parent.width - 32
                text: root.owner ? root.text : ""
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                font.pixelSize: Theme.fontChat
            }
        }

        Loader {
            width: parent.width
            active: root.agent
            visible: active
            sourceComponent: MarkdownView {
                blocks: Markdown.blocks(root.text)
                fontSize: Theme.fontChat
                onLinkActivated: link => Actions.askOpen(link)
            }
        }
        Text {
            visible: root.kind === "writing" && text !== ""
            width: parent.width
            text: root.kind === "writing" ? root.text : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.text
            font.pixelSize: Theme.fontChat
            lineHeight: 1.25
        }

        RowLayout {
            visible: root.notice
            width: parent.width
            spacing: 8
            Icon {
                Layout.alignment: Qt.AlignTop
                name: root.kind === "error" ? "shield" : "check"
                size: 15
                color: root.kind === "error" ? Theme.danger : Theme.muted
            }
            TextEdit {
                Layout.fillWidth: true
                text: root.notice ? root.text : ""
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                color: root.kind === "error" ? Theme.danger : Theme.muted
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                font.pixelSize: Theme.fontSmall
            }
        }

        Repeater {
            model: root.kind === "agent" && root.details.tasks ? root.details.tasks : []
            DevTaskRow {
                required property var modelData
                width: body.width
                task: modelData
            }
        }
        ToolRows {
            visible: root.kind === "agent" && calls.length > 0
            width: parent.width
            calls: root.details.tools || []
        }
        RowLayout {
            visible: root.kind === "agent"
            spacing: 4
            IconButton {
                implicitWidth: 26
                implicitHeight: 26
                iconSize: 14
                iconName: "copy"
                tip: qsTr("Copiar resposta")
                onClicked: Actions.copy(root.text)
            }
            Text {
                text: root.time > 0 ? Qt.formatTime(new Date(root.time), "hh:mm") : ""
                color: Theme.faint
                font.pixelSize: Theme.fontTiny
            }
        }
    }
}
