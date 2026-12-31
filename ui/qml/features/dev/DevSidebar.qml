import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// The projects and the sessions of each one. At the bottom: team, accounts and spaces, and the disk.
Rectangle {
    id: root
    property string view: "sessions"
    property string current: ""
    property var openTabs: []
    /// Collapsed projects: {project_id: true}.
    property var folded: Ui.value("dev.folded", ({})) || ({})
    signal addProject
    signal newSession(string projectId, string mode)
    signal openSession(string sessionId)
    signal go(string view)

    color: Theme.sidebar

    /// Everything starts at the same distance from the side: titles, projects, sessions and the entries at the bottom.
    readonly property int edge: 20

    function fold(id) {
        const next = Object.assign({}, folded)
        next[id] = !next[id]
        folded = next
        Ui.setValue("dev.folded", next)
    }

    ConfirmDialog {
        id: removeDialog
        heading: qsTr("Tirar %1 da lista?").arg(payload ? payload.name : "")
        message: qsTr("A pasta e o repositório continuam onde estão. As conversas deste projeto saem da tela.")
        confirmText: qsTr("Tirar da lista")
        destructive: true
        onConfirmed: data => Dev.call(root, "projects/remove", { project_id: data.project_id })
    }
    ConfirmDialog {
        id: allowDialog
        heading: qsTr("Deixar os agentes editarem esta pasta?")
        message: payload ? payload.root_path + "\n\n" + qsTr("Antes da primeira mudança e depois de cada rodada, o Zabot guarda um ponto de volta. Sem esta permissão, os agentes trabalham em uma cópia temporária.") : ""
        confirmText: qsTr("Permitir")
        onConfirmed: data => Dev.call(root, "projects/update", { project_id: data.project_id, allow_write: true })
    }

    AppMenu {
        id: projectMenu
        property var target: ({})
        implicitWidth: 320
        Repeater {
            model: Labels.modes
            AppMenuItem {
                required property var modelData
                iconName: modelData.key === "project" ? "folder" : modelData.key === "temporary" ? "layers" : "book"
                text: modelData.title
                onTriggered: root.newSession(projectMenu.target.project_id, modelData.key)
            }
        }
        AppMenuSeparator {}
        AppMenuItem {
            iconName: "shield"
            text: qsTr("Permitir editar a pasta")
            enabled: projectMenu.target.may_write === false
            onTriggered: allowDialog.ask(projectMenu.target)
        }
        AppMenuItem {
            iconName: "folder"
            text: qsTr("Abrir a pasta")
            enabled: projectMenu.target.state === "local"
            onTriggered: Actions.openFolder(projectMenu.target.root_path)
        }
        AppMenuItem {
            iconName: "external"
            text: qsTr("Abrir no GitHub")
            enabled: (projectMenu.target.github_repo || "") !== ""
            onTriggered: Actions.openWeb("https://github.com/" + projectMenu.target.github_repo)
        }
        AppMenuSeparator {}
        AppMenuItem {
            iconName: "trash"
            text: qsTr("Tirar da lista")
            onTriggered: removeDialog.ask(projectMenu.target)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: root.edge
            Layout.rightMargin: 8
            Layout.topMargin: 12
            Layout.bottomMargin: 8
            Text {
                Layout.fillWidth: true
                text: qsTr("Projetos")
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
            }
            IconButton {
                iconName: "folder-plus"
                tip: qsTr("Adicionar projeto")
                onClicked: root.addProject()
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: Dev.projects
            // Every change replaces the whole list: the position goes back to where it was.
            property real kept: 0
            onContentYChanged: if (moving) kept = contentY
            onModelChanged: Qt.callLater(() => contentY = Math.min(kept, Math.max(0, contentHeight - height)))
            ScrollBar.vertical: ScrollBar {}

            delegate: Column {
                id: project
                required property var modelData
                readonly property bool isFolded: root.folded[modelData.project_id] === true
                width: ListView.view.width
                spacing: 2
                bottomPadding: 22

                Rectangle {
                    x: 8
                    width: parent.width - 16
                    height: 36
                    radius: Theme.radiusSmall
                    color: projectMouse.containsMouse || plus.hovered || more.hovered ? Theme.hover : "transparent"
                    MouseArea {
                        id: projectMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: mouse => {
                            if (mouse.button === Qt.RightButton) {
                                projectMenu.target = project.modelData
                                projectMenu.popup()
                            } else {
                                root.fold(project.modelData.project_id)
                            }
                        }
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: root.edge - 8
                        anchors.rightMargin: 4
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: project.modelData.name
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                            ToolTip.visible: projectMouse.containsMouse
                            ToolTip.delay: 700
                            ToolTip.text: project.modelData.state === "remote" ? qsTr("%1, ainda não baixado").arg(project.modelData.github_repo)
                                                                              : project.modelData.root_path
                        }
                        TypingDots {
                            visible: project.modelData.cloning === true
                        }
                        // A closed project tells how many sessions it hides.
                        Text {
                            visible: project.isFolded && project.modelData.sessions.length > 0
                            text: project.modelData.sessions.length
                            color: Theme.faint
                            font.pixelSize: Theme.fontCaption
                        }
                        IconButton {
                            id: more
                            implicitWidth: 26
                            implicitHeight: 26
                            iconSize: 15
                            iconName: "more"
                            tip: qsTr("Opções do projeto")
                            opacity: projectMouse.containsMouse || hovered || plus.hovered || visualFocus ? 1 : 0
                            onClicked: {
                                projectMenu.target = project.modelData
                                projectMenu.popup(more, 0, more.height)
                            }
                        }
                        IconButton {
                            id: plus
                            implicitWidth: 26
                            implicitHeight: 26
                            iconSize: 15
                            iconName: "plus"
                            tip: qsTr("Nova sessão neste projeto")
                            onClicked: root.newSession(project.modelData.project_id, "project")
                        }
                    }
                }

                Repeater {
                    model: project.isFolded ? [] : project.modelData.sessions
                    Rectangle {
                        id: session
                        required property var modelData
                        readonly property bool chosen: root.view === "sessions" && modelData.session_id === root.current
                        readonly property bool open: root.openTabs.indexOf(modelData.session_id) >= 0
                        x: 8
                        width: project.width - 16
                        height: 35
                        radius: Theme.radiusSmall
                        color: chosen ? Theme.raised : sessionMouse.containsMouse ? Theme.hover : "transparent"
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.title
                        MouseArea {
                            id: sessionMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.openSession(session.modelData.session_id)
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: root.edge - 8
                            anchors.rightMargin: 10
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: session.modelData.title
                                color: session.chosen || session.open ? Theme.text : Theme.secondary
                                font.pixelSize: Theme.fontBody
                                elide: Text.ElideRight
                            }
                            DevDot {
                                visible: working || session.modelData.state === "waiting" || session.modelData.state === "held"
                                status: session.modelData.state
                            }
                            Text {
                                text: Labels.ago(session.modelData.updated_at_ms)
                                color: Theme.faint
                                font.pixelSize: Theme.fontTiny
                            }
                        }
                    }
                }
            }

            Column {
                anchors.centerIn: parent
                width: parent.width - 40
                spacing: 12
                visible: list.count === 0 && Dev.ready
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Nenhum projeto ainda.")
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
                AppButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    kind: "primary"
                    text: qsTr("Adicionar projeto")
                    onClicked: root.addProject()
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: Theme.border
        }
        Repeater {
            model: [
                { key: "team", icon: "bot", title: qsTr("Equipe") },
                { key: "spaces", icon: "layers", title: qsTr("Contas e espaços") },
                { key: "disk", icon: "trash", title: qsTr("Disco") }
            ]
            AbstractButton {
                id: entry
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                Layout.topMargin: 4
                implicitHeight: 36
                hoverEnabled: true
                Accessible.name: modelData.title
                onClicked: root.go(modelData.key)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: root.view === entry.modelData.key ? Theme.raised : entry.hovered ? Theme.hover : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 10
                    Icon {
                        Layout.leftMargin: root.edge - 8
                        name: entry.modelData.icon
                        size: 17
                        color: Theme.muted
                    }
                    Text {
                        Layout.fillWidth: true
                        text: entry.modelData.title
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                    Text {
                        readonly property bool over: Dev.disk.used_bytes > Dev.disk.limit_bytes
                        visible: entry.modelData.key === "disk" && Dev.disk.used_bytes !== undefined
                        Layout.rightMargin: 8
                        text: visible ? qsTr("%1 de %2").arg(Labels.size(Dev.disk.used_bytes)).arg(Labels.size(Dev.disk.limit_bytes)) : ""
                        color: over ? Theme.warning : Theme.faint
                        font.pixelSize: Theme.fontTiny
                    }
                }
            }
        }
        Item {
            implicitHeight: 8
        }
    }
}
