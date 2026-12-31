import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Dev mode (ADR-0022): projects on the left, the open sessions in tabs or side by side, and the panel of the
// current session on the right. There is no agent to create: the chosen team runs each session.
Item {
    id: root
    property string view: Ui.value("dev.view", "sessions")
    onViewChanged: Ui.setValue("dev.view", view)
    property string current: ""
    property bool side: Ui.value("dev.side", false) === true
    property bool panelOpen: Ui.value("dev.panelOpen", false) === true
    property string panelTab: Ui.value("dev.panel", "changes")
    property string teamSession: ""
    property bool restored: false
    signal failed(string message)

    /// How many sessions fit side by side, and which ones show.
    readonly property int room: panes.width < 760 || panes.height < 620 ? 2 : 4
    property var openTabs: []
    readonly property var shown: {
        if (!side)
            return current === "" ? [] : [current]
        const at = Math.max(0, openTabs.indexOf(current))
        const start = Math.max(0, Math.min(at, openTabs.length - room))
        return openTabs.slice(start, start + room)
    }
    readonly property var now: {
        Dev.projects
        return current === "" ? ({}) : Dev.session(current)
    }

    onSideChanged: Ui.setValue("dev.side", side)
    onPanelOpenChanged: Ui.setValue("dev.panelOpen", panelOpen)
    onPanelTabChanged: Ui.setValue("dev.panel", panelTab)
    onCurrentChanged: if (restored) Ui.setValue("dev.current", current)
    onOpenTabsChanged: if (restored) Ui.setValue("dev.tabs", openTabs.join(","))

    function openSession(id) {
        view = "sessions"
        if (openTabs.indexOf(id) < 0) {
            tabs.append({ sessionId: id })
            openTabs = openTabs.concat([id])
        }
        current = id
        Qt.callLater(focusCurrent)
    }
    function focusCurrent() {
        for (let i = 0; i < repeater.count; ++i) {
            const pane = repeater.itemAt(i)
            if (pane && pane.sessionId === current)
                pane.focusInput()
        }
    }
    function closeTab(id) {
        const at = openTabs.indexOf(id)
        if (at < 0)
            return
        tabs.remove(at)
        const next = openTabs.filter(x => x !== id)
        openTabs = next
        if (current === id)
            current = next.length === 0 ? "" : next[Math.min(at, next.length - 1)]
    }
    function newSession(projectId, mode) {
        Dev.call(root, "sessions/open", { project_id: projectId, mode: mode }, (ok, r, why) => {
            if (ok) {
                justOpened[r.session_id] = true
                openSession(r.session_id)
            } else {
                Dev.failed(why)
            }
        })
    }
    function startAdd() {
        addDialog.start()
    }
    function newHere() {
        const project = now.project || Dev.projects[0]
        if (project)
            newSession(project.project_id, "project")
        else
            startAdd()
    }
    function settle() {
        if (!Dev.ready)
            return
        const alive = {}
        for (const p of Dev.projects) {
            for (const s of p.sessions)
                alive[s.session_id] = true
        }
        if (!restored) {
            for (const id of String(Ui.value("dev.tabs", "")).split(",")) {
                if (alive[id]) {
                    tabs.append({ sessionId: id })
                    openTabs = openTabs.concat([id])
                }
            }
            const last = Ui.value("dev.current", "")
            current = openTabs.indexOf(last) >= 0 ? last : (openTabs[0] || "")
            restored = true
            return
        }
        // Closed somewhere else (the terminal).
        for (const id of openTabs.filter(id => !alive[id] && !justOpened[id]))
            closeTab(id)
        for (const id of openTabs.filter(id => alive[id]))
            justOpened[id] = undefined
    }
    /// Sessions opened just now, which the list of projects has not brought yet.
    property var justOpened: ({})
    Component.onCompleted: settle()
    Connections {
        target: Dev
        function onProjectsChanged() {
            root.settle()
        }
        function onReadyChanged() {
            root.settle()
        }
        function onFailed(message) {
            root.failed(message)
        }
    }

    ListModel {
        id: tabs
    }
    DevAddProject {
        id: addDialog
        onAdded: project => root.newSession(project.project_id, "project")
    }
    DevDialog {
        id: teamDialog
        wide: 920
        heading: qsTr("Equipe desta sessão")
        ScrollView {
            id: teamScroll
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(teamEditor.implicitHeight, root.height - 160)
            contentWidth: availableWidth
            clip: true
            DevTeamEditor {
                id: teamEditor
                width: teamScroll.availableWidth
                scope: root.teamSession === "" ? "global" : "session"
                scopeId: root.teamSession
                projectId: {
                    const found = Dev.session(root.teamSession).project
                    return found ? found.project_id : ""
                }
            }
        }
        AppButton {
            Layout.alignment: Qt.AlignRight
            kind: "ghost"
            text: qsTr("Mudar a equipe padrão")
            onClicked: {
                teamDialog.close()
                root.view = "team"
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        DevSidebar {
            Layout.preferredWidth: 272
            Layout.fillHeight: true
            visible: root.width > 640
            view: root.view
            current: root.current
            openTabs: root.openTabs
            onAddProject: root.startAdd()
            onNewSession: (projectId, mode) => root.newSession(projectId, mode)
            onOpenSession: id => root.openSession(id)
            onGo: view => root.view = view
        }
        Rectangle {
            Layout.fillHeight: true
            implicitWidth: 1
            color: Theme.border
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Loader {
                anchors.fill: parent
                active: root.view !== "sessions"
                sourceComponent: root.view === "team" ? teamPage : root.view === "spaces" ? spacesPage : diskPage
            }
            Component {
                id: teamPage
                DevTeamPage {}
            }
            Component {
                id: spacesPage
                DevSpacesPage {}
            }
            Component {
                id: diskPage
                DevDiskPage {
                    onOpened: id => {
                        root.justOpened[id] = true
                        root.openSession(id)
                    }
                }
            }

            ColumnLayout {
                anchors.fill: parent
                visible: root.view === "sessions"
                spacing: 0

                // Tabs of the open sessions.
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    Layout.fillHeight: false
                    Layout.leftMargin: 8
                    Layout.rightMargin: 8
                    visible: root.openTabs.length > 0
                    spacing: 4
                    ListView {
                        id: tabList
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        currentIndex: root.openTabs.indexOf(root.current)
                        highlightFollowsCurrentItem: true
                        highlightMoveDuration: 120
                        orientation: ListView.Horizontal
                        clip: true
                        spacing: 4
                        boundsBehavior: Flickable.StopAtBounds
                        model: root.openTabs
                        delegate: Rectangle {
                            id: tab
                            required property string modelData
                            readonly property var info: {
                                Dev.projects
                                return Dev.session(modelData).session || ({})
                            }
                            readonly property bool chosen: modelData === root.current
                            width: Math.min(220, tabRow.implicitWidth + 16)
                            height: 32
                            radius: Theme.radiusSmall
                            color: chosen ? Theme.raised : tabMouse.containsMouse ? Theme.hover : "transparent"
                            MouseArea {
                                id: tabMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                                onClicked: mouse => mouse.button === Qt.MiddleButton ? root.closeTab(tab.modelData) : root.openSession(tab.modelData)
                            }
                            RowLayout {
                                id: tabRow
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 4
                                spacing: 7
                                DevDot {
                                    status: tab.info.state || "idle"
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: tab.info.title || qsTr("Nova sessão")
                                    color: tab.chosen ? Theme.text : Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideRight
                                }
                                IconButton {
                                    implicitWidth: 24
                                    implicitHeight: 24
                                    iconSize: 12
                                    iconName: "close"
                                    tip: qsTr("Fechar a aba (a sessão continua)")
                                    onClicked: root.closeTab(tab.modelData)
                                }
                            }
                        }
                    }
                    IconButton {
                        iconName: "plus"
                        tip: qsTr("Nova sessão neste projeto")
                        onClicked: root.newHere()
                    }
                    IconButton {
                        iconName: "columns"
                        tip: root.side ? qsTr("Uma sessão por vez") : qsTr("Sessões lado a lado")
                        active: root.side
                        enabled: root.openTabs.length > 1
                        onClicked: root.side = !root.side
                    }
                    IconButton {
                        iconName: "panel"
                        tip: qsTr("Mostrar ou esconder o painel")
                        active: root.panelOpen
                        onClicked: root.panelOpen = !root.panelOpen
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    visible: root.openTabs.length > 0
                    color: Theme.border
                }

                // The sessions stay alive behind the tabs; only the chosen ones show.
                Item {
                    id: panes
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    readonly property int columns: root.shown.length < 2 ? 1 : width < 760 ? 1 : 2
                    readonly property int rows: Math.max(1, Math.ceil(root.shown.length / columns))
                    Repeater {
                        id: repeater
                        model: tabs
                        DevPane {
                            id: pane
                            readonly property int at: root.shown.indexOf(sessionId)
                            readonly property bool last: at === root.shown.length - 1 && root.shown.length % panes.columns === 1 && panes.columns > 1
                            visible: at >= 0
                            x: (Math.max(0, at) % panes.columns) * panes.width / panes.columns
                            y: Math.floor(Math.max(0, at) / panes.columns) * panes.height / panes.rows
                            width: last ? panes.width : panes.width / panes.columns
                            height: panes.height / panes.rows
                            current: sessionId === root.current
                            marked: root.shown.length > 1
                            onActivated: root.current = sessionId
                            onClosed: root.closeTab(sessionId)
                            onShowPanel: tab => {
                                root.current = sessionId
                                root.panelTab = tab
                                root.panelOpen = true
                            }
                            onEditTeam: {
                                root.teamSession = sessionId
                                teamDialog.open()
                            }
                            Rectangle {
                                anchors.right: parent.right
                                width: 1
                                height: parent.height
                                visible: pane.x + pane.width < panes.width - 1
                                color: Theme.border
                            }
                            Rectangle {
                                width: parent.width
                                height: 1
                                visible: pane.y > 1
                                color: Theme.border
                            }
                        }
                    }
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(460, parent.width - 48)
                        visible: root.openTabs.length === 0
                        spacing: 14
                        Icon {
                            Layout.alignment: Qt.AlignHCenter
                            name: "terminal"
                            size: 34
                            color: Theme.muted
                        }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: Dev.error !== "" ? qsTr("O modo dev não abriu") : Dev.projects.length === 0 ? qsTr("Comece por um projeto") : qsTr("Abra uma sessão")
                            color: Theme.text
                            font.pixelSize: Theme.fontDisplay
                            font.weight: Font.DemiBold
                        }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            text: Dev.error !== "" ? Dev.error
                                  : Dev.projects.length === 0 ? qsTr("Escolha um repositório do GitHub ou uma pasta deste computador. Dentro do projeto, você abre quantas sessões quiser.")
                                                              : qsTr("Use o + ao lado de um projeto para começar uma conversa nele.")
                            color: Theme.muted
                            font.pixelSize: Theme.fontBody
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            visible: Dev.ready
                            spacing: 8
                            AppButton {
                                kind: Dev.projects.length === 0 ? "primary" : "secondary"
                                text: qsTr("Adicionar projeto")
                                onClicked: root.startAdd()
                            }
                            AppButton {
                                text: qsTr("Montar a equipe")
                                onClicked: root.view = "team"
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillHeight: true
            implicitWidth: 1
            visible: panel.visible
            color: Theme.border
        }
        DevSide {
            id: panel
            Layout.preferredWidth: Math.max(340, Math.min(620, root.width * 0.32))
            Layout.fillHeight: true
            visible: root.view === "sessions" && root.panelOpen && root.current !== "" && root.width > 980
            sessionId: root.current
            info: root.now.session || ({})
            project: root.now.project || ({})
            tab: root.panelTab
            onPicked: tab => root.panelTab = tab
            onClosed: root.panelOpen = false
        }
    }
}
