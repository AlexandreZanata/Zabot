import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// The right panel: what the current session changed, the terminal, the files, the memory and the delivery.
Rectangle {
    id: root
    property string sessionId
    property var info: ({})
    property var project: ({})
    property string tab: "changes"
    signal picked(string tab)
    signal closed
    readonly property string folder: info.folder || (project.state === "local" ? project.root_path : "") || ""
    color: Theme.sidebar

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 46
            Layout.fillHeight: false
            Layout.leftMargin: 6
            Layout.rightMargin: 8
            spacing: 0
            Repeater {
                model: [
                    { key: "changes", title: qsTr("Alterações") },
                    { key: "terminal", title: qsTr("Terminal") },
                    { key: "files", title: qsTr("Arquivos") },
                    { key: "memory", title: qsTr("Memória") },
                    { key: "delivery", title: qsTr("Entrega") }
                ]
                AbstractButton {
                    id: tabButton
                    required property var modelData
                    readonly property bool chosen: root.tab === modelData.key
                    Layout.fillHeight: true
                    leftPadding: 8
                    rightPadding: 8
                    hoverEnabled: true
                    onClicked: root.picked(modelData.key)
                    contentItem: Text {
                        text: tabButton.modelData.title
                        color: tabButton.chosen ? Theme.text : tabButton.hovered ? Theme.secondary : Theme.muted
                        font.pixelSize: Theme.fontSmall
                        font.weight: tabButton.chosen ? Font.DemiBold : Font.Normal
                        verticalAlignment: Text.AlignVCenter
                    }
                    background: Item {
                        Rectangle {
                            anchors.bottom: parent.bottom
                            x: 8
                            width: parent.width - 16
                            height: 2
                            visible: tabButton.chosen
                            color: Theme.accent
                        }
                    }
                }
            }
            Item {
                Layout.fillWidth: true
            }
            IconButton {
                iconName: "close"
                tip: qsTr("Fechar o painel")
                onClicked: root.closed()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            DevChanges {
                anchors.fill: parent
                visible: root.tab === "changes"
                sessionId: root.sessionId
                info: root.info
            }
            DevTerminal {
                anchors.fill: parent
                visible: root.tab === "terminal"
                key: root.sessionId === "" ? "" : "dev:" + root.sessionId
                folder: root.folder
            }
            DevFiles {
                anchors.fill: parent
                visible: root.tab === "files"
                folder: root.folder
            }
            DevMemory {
                anchors.fill: parent
                visible: root.tab === "memory"
                projectId: root.project.project_id || ""
            }
            DevDelivery {
                anchors.fill: parent
                visible: root.tab === "delivery"
                sessionId: root.sessionId
                info: root.info
                project: root.project
            }
        }
    }
}
