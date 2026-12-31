import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// One session: header, conversation, requests to confirm and the message field.
Item {
    id: root
    required property string sessionId
    property bool current: false
    /// With more than one session in view, the current one gets a border.
    property bool marked: false
    signal activated
    signal closed
    signal showPanel(string tab)
    signal editTeam

    readonly property alias model: session
    readonly property var info: session.info
    readonly property string status: info.state || "idle"
    readonly property bool busy: Labels.busy(info.state)
    readonly property var project: Dev.projects.find(p => p.project_id === info.project_id) || ({})
    readonly property var chief: session.team.find(e => e.role === "orchestrator") || null
    /// What the team lacks to start, in words.
    readonly property string missing: Labels.missing(session.team)
    readonly property string chiefName: {
        if (!chief)
            return ""
        const agent = Dev.agents.find(a => a.agent === chief.agent)
        const space = Dev.spaces.find(s => s.space_id === chief.space_id)
        return (agent ? agent.title : chief.agent) + (chief.model ? " · " + Labels.modelTitle(agent, chief.space_id, chief.model) : "") + (space ? " · " + space.name : "")
    }

    function send() {
        const text = input.text.trim()
        if (text === "")
            return
        input.text = ""
        list.follow = true
        Dev.call(root, "sessions/send", { session_id: sessionId, text: text }, (ok, r, error) => {
            if (!ok) {
                input.text = text
                Dev.failed(error)
            }
        })
    }
    function focusInput() {
        input.forceActiveFocus()
    }

    DevSessionModel {
        id: session
        sessionId: root.sessionId
    }

    TapHandler {
        onPressedChanged: if (pressed) root.activated()
    }

    ConfirmDialog {
        id: closeDialog
        heading: qsTr("Encerrar esta sessão?")
        message: root.info.has_changes
                 ? qsTr("Há alterações que não foram entregues. Na pasta do projeto, elas continuam nos arquivos. Em uma cópia temporária, elas ficam guardadas por 7 dias em uma referência do git.")
                 : qsTr("A conversa sai da lista. Nenhum arquivo é apagado.")
        confirmText: qsTr("Encerrar")
        destructive: root.info.has_changes === true
        onConfirmed: Dev.call(root, "sessions/close", { session_id: root.sessionId, discard: true }, (ok, r, error) => {
            if (ok)
                root.closed()
            else
                Dev.failed(error)
        })
    }
    DevDialog {
        id: renameDialog
        heading: qsTr("Renomear sessão")
        wide: 420
        onOpened: {
            nameField.text = root.info.title || ""
            nameField.selectAll()
            nameField.forceActiveFocus()
        }
        function save() {
            Dev.call(root, "sessions/rename", { session_id: root.sessionId, title: nameField.text })
            close()
        }
        AppTextField {
            id: nameField
            Layout.fillWidth: true
            onAccepted: renameDialog.save()
        }
        AppButton {
            Layout.alignment: Qt.AlignRight
            kind: "primary"
            text: qsTr("Salvar")
            onClicked: renameDialog.save()
        }
    }

    AppMenu {
        id: menu
        AppMenuItem {
            iconName: "bot"
            text: qsTr("Equipe desta sessão")
            onTriggered: root.editTeam()
        }
        AppMenuItem {
            iconName: "edit"
            text: qsTr("Renomear")
            onTriggered: renameDialog.open()
        }
        AppMenuItem {
            iconName: "folder"
            text: qsTr("Abrir a pasta")
            enabled: (root.info.folder || "") !== ""
            onTriggered: Actions.openFolder(root.info.folder)
        }
        AppMenuSeparator {}
        AppMenuItem {
            iconName: "trash"
            text: qsTr("Encerrar sessão")
            enabled: !root.busy
            onTriggered: closeDialog.ask({})
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 46
            color: "transparent"
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 8
                spacing: 8
                DevDot {
                    status: root.status
                }
                Text {
                    Layout.fillWidth: true
                    Layout.maximumWidth: implicitWidth + 4
                    textFormat: Text.PlainText
                    text: root.info.title || ""
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                Text {
                    visible: root.width > 560
                    textFormat: Text.PlainText
                    text: root.project.name || ""
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
                Item {
                    Layout.fillWidth: true
                }
                Chip {
                    visible: root.status !== "idle"
                    text: Labels.state(root.status).title
                    tone: Labels.state(root.status).tone
                }
                AppButton {
                    visible: root.info.has_changes === true && !root.busy
                    implicitHeight: 30
                    leftPadding: 12
                    rightPadding: 12
                    font.pixelSize: Theme.fontSmall
                    iconName: "upload"
                    text: qsTr("Entregar")
                    onClicked: root.showPanel("delivery")
                }
                IconButton {
                    iconName: "file"
                    tip: qsTr("Alterações")
                    onClicked: root.showPanel("changes")
                }
                IconButton {
                    id: moreButton
                    iconName: "more"
                    tip: qsTr("Opções da sessão")
                    onClicked: menu.popup(moreButton, moreButton.width - menu.width, moreButton.height)
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: root.current && root.marked ? Theme.accent : Theme.border
            }
        }

        // Why a temporary folder is still there, or why the delivery stopped.
        Rectangle {
            Layout.fillWidth: true
            Layout.margins: 12
            Layout.bottomMargin: 0
            visible: (root.info.state_reason || "") !== "" && !root.busy
            implicitHeight: reason.implicitHeight + 16
            radius: Theme.radiusSmall
            color: Theme.warningTint
            Text {
                id: reason
                x: 12
                y: 8
                width: parent.width - 24
                textFormat: Text.PlainText
                text: root.info.state_reason || ""
                color: Theme.text
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            topMargin: 18
            bottomMargin: 8
            boundsBehavior: Flickable.StopAtBounds
            model: session
            cacheBuffer: 600
            /// Follows the end until the owner scrolls up.
            property bool follow: true
            onMovementEnded: follow = atYEnd
            onContentHeightChanged: if (follow) Qt.callLater(positionViewAtEnd)
            onHeightChanged: if (follow) Qt.callLater(positionViewAtEnd)
            ScrollBar.vertical: ScrollBar {
                onPressedChanged: if (!pressed) list.follow = list.atYEnd
            }
            delegate: DevMessage {
                width: ListView.view.width
            }
            footer: Item {
                width: ListView.view.width
                implicitHeight: root.busy ? working.implicitHeight + 16 : 0
                visible: root.busy
                ColumnLayout {
                    id: working
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: Math.min(860, parent.width - 40)
                    spacing: 6
                    Repeater {
                        model: root.busy ? session.tasks : []
                        DevTaskRow {
                            required property var modelData
                            Layout.fillWidth: true
                            task: modelData
                        }
                    }
                    ToolRows {
                        Layout.fillWidth: true
                        visible: calls.length > 0
                        calls: session.tools
                    }
                    RowLayout {
                        spacing: 8
                        TypingDots {
                            running: root.busy
                        }
                        Text {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 700
                            textFormat: Text.PlainText
                            text: root.status === "preparing" ? qsTr("Preparando a pasta") : root.status === "delivering" ? qsTr("Enviando ao GitHub")
                                  : session.thought.trim() !== "" ? session.thought.trim().split("\n").pop() : qsTr("Trabalhando")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }
            }

            Column {
                anchors.centerIn: parent
                width: Math.min(440, parent.width - 40)
                spacing: 10
                visible: session.loaded && session.count === 0
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: root.project.name || ""
                    color: Theme.text
                    font.pixelSize: Theme.fontDisplay
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: root.missing === "" ? qsTr("%1 comanda e divide o trabalho com a equipe.").arg(root.chiefName)
                                              : qsTr("Antes de começar, escolha %1.").arg(root.missing)
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                    textFormat: Text.PlainText
                }
                AppButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    kind: root.missing === "" ? "secondary" : "primary"
                    text: root.missing === "" ? qsTr("Ver a equipe") : qsTr("Montar a equipe")
                    onClicked: root.editTeam()
                }
            }
        }

        Repeater {
            model: session.approvals
            Rectangle {
                id: ask
                required property var modelData
                Layout.fillWidth: true
                Layout.leftMargin: 20
                Layout.rightMargin: 20
                Layout.bottomMargin: 8
                Layout.maximumWidth: 860
                Layout.alignment: Qt.AlignHCenter
                implicitHeight: askColumn.implicitHeight + 24
                radius: Theme.radius
                color: Theme.warningTint
                border.width: 1
                border.color: Theme.warning
                function decide(yes, always) {
                    Dev.call(root, "approvals/decide", { approval_id: ask.modelData.approval_id, approve: yes, remember: always === true })
                }
                ColumnLayout {
                    id: askColumn
                    x: 14
                    y: 12
                    width: parent.width - 28
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: ask.modelData.title
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(160, detail.implicitHeight)
                        visible: ask.modelData.detail !== ""
                        clip: true
                        contentWidth: availableWidth
                        TextEdit {
                            id: detail
                            width: parent.width
                            text: ask.modelData.detail
                            textFormat: TextEdit.PlainText
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            color: Theme.secondary
                            font.family: Theme.mono
                            font.pixelSize: Theme.fontCaption
                        }
                    }
                    RowLayout {
                        Layout.alignment: Qt.AlignRight
                        spacing: 8
                        AppButton {
                            implicitHeight: 32
                            kind: "ghost"
                            text: qsTr("Recusar")
                            onClicked: ask.decide(false)
                        }
                        AppButton {
                            implicitHeight: 32
                            visible: !!ask.modelData.can_remember
                            text: qsTr("Sempre neste repositório")
                            onClicked: ask.decide(true, true)
                        }
                        AppButton {
                            implicitHeight: 32
                            kind: "primary"
                            text: qsTr("Permitir")
                            onClicked: ask.decide(true)
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.maximumWidth: 900
            Layout.alignment: Qt.AlignHCenter
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.bottomMargin: 14
            implicitHeight: composer.implicitHeight + 12
            radius: Theme.radiusLarge
            color: Theme.surface
            border.width: 1
            border.color: input.activeFocus ? Theme.borderStrong : Theme.border
            ColumnLayout {
                id: composer
                x: 6
                y: 6
                width: parent.width - 12
                spacing: 2
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(200, Math.max(44, input.implicitHeight))
                    contentWidth: availableWidth
                    TextArea {
                        id: input
                        background: null
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        placeholderText: root.busy ? qsTr("Escreva o próximo pedido") : qsTr("O que vamos fazer neste projeto?")
                        placeholderTextColor: Theme.placeholder
                        color: Theme.text
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                        font.pixelSize: Theme.fontChat
                        topPadding: 10
                        leftPadding: 10
                        Accessible.name: qsTr("Mensagem para a sessão")
                        Keys.onPressed: event => {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                                event.accepted = true
                                root.send()
                            } else if (event.key === Qt.Key_Escape && root.busy) {
                                event.accepted = true
                                Dev.call(root, "sessions/stop", { session_id: root.sessionId })
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    AbstractButton {
                        id: teamButton
                        Layout.fillWidth: true
                        Layout.maximumWidth: implicitWidth
                        implicitHeight: 30
                        leftPadding: 10
                        rightPadding: 10
                        hoverEnabled: true
                        onClicked: root.editTeam()
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Equipe desta sessão")
                        background: Rectangle {
                            radius: height / 2
                            color: teamButton.hovered ? Theme.hover : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 6
                            ProviderLogo {
                                visible: root.chief !== null
                                agent: root.chief ? root.chief.agent : ""
                                size: 15
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: root.chief ? root.chiefName : qsTr("Montar a equipe")
                                color: Theme.secondary
                                font.pixelSize: Theme.fontCaption
                                elide: Text.ElideRight
                            }
                        }
                    }
                    Text {
                        visible: root.width > 520
                        textFormat: Text.PlainText
                        text: Labels.modeTitle(root.info.folder_kind || root.info.mode)
                        color: Theme.faint
                        font.pixelSize: Theme.fontCaption
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    Text {
                        readonly property var used: root.info.usage || []
                        readonly property real tokens: used.reduce((sum, u) => sum + u.tokens, 0)
                        visible: root.width > 520 && tokens > 0
                        text: qsTr("%1 tokens").arg(Labels.tokens(tokens))
                        color: Theme.faint
                        font.pixelSize: Theme.fontCaption
                        HoverHandler {
                            id: usageHover
                        }
                        ToolTip.visible: usageHover.hovered
                        ToolTip.text: used.map(u => {
                            const agent = Dev.agents.find(a => a.agent === u.agent)
                            return qsTr("%1, %2: %4 tokens em %3 rodada(s)").arg(agent ? agent.title : u.agent).arg(u.account).arg(u.turns).arg(Labels.tokens(u.tokens))
                        }).join("\n")
                    }
                    IconButton {
                        visible: root.status === "working" || root.status === "preparing"
                        iconName: "stop"
                        tip: qsTr("Parar (Esc)")
                        tint: Theme.danger
                        onClicked: Dev.call(root, "sessions/stop", { session_id: root.sessionId })
                    }
                    IconButton {
                        iconName: "arrow-up"
                        tip: qsTr("Enviar (Enter)")
                        enabled: input.text.trim() !== "" && root.status !== "delivering"
                        active: enabled
                        corner: 16
                        onClicked: root.send()
                    }
                }
            }
        }
    }
}
