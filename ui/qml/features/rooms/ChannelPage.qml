import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Um canal compartilhado (DEC-180..DEC-187): o elenco com quem está com a vez e o estado de cada
// membro, o histórico comum, os arquivos do canal e as ações do dono (Parar, Retomar, Reatribuir,
// Arquivar). O dono escreve só quando a vez é dele; `@nome` escolhe quem age.
Item {
    id: root
    property string roomId: ""

    readonly property var info: {
        Rooms.revision // relê a cada mudança do canal
        return roomId === "" ? ({}) : Rooms.room(roomId)
    }
    readonly property var entries: {
        Rooms.revision
        return roomId === "" ? [] : Rooms.history(roomId)
    }
    readonly property var shared: {
        Rooms.revision
        return roomId === "" ? [] : Rooms.files(roomId)
    }
    readonly property bool active: info.state === "active"
    readonly property bool ownerTurn: active && (info.turn === undefined || info.turn === "")
    property bool filesOpen: false
    // DEC-270: a linha do histórico que a próxima mensagem responde (-1: nenhuma).
    property int replySeq: -1
    property string replyName: ""

    onRoomIdChanged: replySeq = -1

    function stateText(state) {
        switch (state) {
        case "working":
            return qsTr("trabalhando")
        case "queued":
            return qsTr("na fila")
        case "waiting":
            return qsTr("espera você")
        case "failed":
            return qsTr("falhou")
        default:
            return qsTr("livre")
        }
    }
    function stateTone(state) {
        switch (state) {
        case "working":
            return "good"
        case "waiting":
            return "warn"
        case "failed":
            return "bad"
        default:
            return "neutral"
        }
    }
    function sizeText(bytes) {
        if (bytes < 1024)
            return qsTr("%1 B").arg(bytes)
        if (bytes < 1024 * 1024)
            return qsTr("%1 KB").arg(Math.round(bytes / 1024))
        return qsTr("%1 MB").arg((bytes / (1024 * 1024)).toFixed(1))
    }

    onEntriesChanged: Qt.callLater(() => history.positionViewAtEnd())

    Connections {
        target: Rooms
        function onPosted(id) {
            if (id === root.roomId) {
                composer.text = ""
                root.replySeq = -1
            }
        }
    }

    ConfirmDialog {
        id: archiveConfirm
        heading: qsTr("Arquivar o canal?")
        message: qsTr("O que estiver em andamento para e o canal fica só para leitura. As conversas de cada agente continuam com eles.")
        confirmText: qsTr("Arquivar")
        destructive: true
        onConfirmed: Rooms.archive(root.roomId)
    }

    AppMenu {
        id: reassignMenu
        property var target: ({})
        AppMenuItem {
            text: qsTr("Tornar %1 dono da tarefa").arg(reassignMenu.target.name || "")
            enabled: !reassignMenu.target.taskOwner && root.info.state !== "archived"
            onTriggered: Rooms.reassign(root.roomId, reassignMenu.target.bot)
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bg
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Título e ações do dono.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.padLarge
            Layout.bottomMargin: Theme.gap
            spacing: Theme.gap
            Icon {
                name: "channel"
                size: 22
                color: Theme.text
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.info.title || ""
                color: Theme.text
                font.pixelSize: Theme.fontHeading
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Chip {
                text: root.info.state === "stopped" ? qsTr("Parado")
                    : root.info.state === "archived" ? qsTr("Arquivado") : qsTr("Ativo")
                tone: root.info.state === "stopped" ? "warn" : root.info.state === "archived" ? "neutral" : "good"
            }
            IconButton {
                iconName: "folder"
                tip: qsTr("Abrir a pasta do canal")
                onClicked: Actions.openFolder(Rooms.folder(root.roomId))
            }
            AppButton {
                visible: root.active
                iconName: "stop"
                text: qsTr("Parar")
                onClicked: Rooms.stop(root.roomId)
            }
            AppButton {
                visible: root.info.state === "stopped"
                text: qsTr("Retomar")
                kind: "primary"
                onClicked: Rooms.resume(root.roomId)
            }
            AppButton {
                visible: root.info.state !== "archived" && root.info.state !== undefined
                text: qsTr("Arquivar")
                kind: "ghost"
                onClicked: archiveConfirm.ask(root.roomId)
            }
        }

        // O elenco: quem está com a vez, o dono da tarefa e o estado de cada um.
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.padLarge
            Layout.rightMargin: Theme.padLarge
            spacing: Theme.gap
            Repeater {
                model: root.info.members || []
                AbstractButton {
                    id: member
                    required property var modelData
                    implicitHeight: 40
                    implicitWidth: line.implicitWidth + 24
                    hoverEnabled: true
                    Accessible.name: qsTr("%1, %2").arg(modelData.name).arg(root.stateText(modelData.state))
                    ToolTip.visible: hovered && modelData.detail !== ""
                    ToolTip.text: modelData.detail
                    onClicked: {
                        reassignMenu.target = modelData
                        reassignMenu.popup(member, 0, member.height + 4)
                    }
                    background: Rectangle {
                        radius: 20
                        color: member.modelData.hasTurn ? Theme.accentTint : member.hovered ? Theme.hover : Theme.surface
                        border.width: member.modelData.hasTurn ? 1 : 0
                        border.color: Theme.accent
                    }
                    contentItem: RowLayout {
                        id: line
                        spacing: 6
                        Text {
                            textFormat: Text.PlainText
                            Layout.leftMargin: 12
                            text: member.modelData.name
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: member.modelData.hasTurn ? Font.DemiBold : Font.Normal
                        }
                        Text {
                            textFormat: Text.PlainText
                            visible: member.modelData.taskOwner
                            text: qsTr("· dono da tarefa")
                            color: Theme.muted
                            font.pixelSize: Theme.fontCaption
                        }
                        Chip {
                            Layout.rightMargin: 12
                            text: member.modelData.hasTurn && member.modelData.state === "idle" ? qsTr("com a vez")
                                                                                                : root.stateText(member.modelData.state)
                            tone: root.stateTone(member.modelData.state)
                        }
                    }
                }
            }
        }

        // Quem está com a vez e os arquivos do canal.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.padLarge
            Layout.rightMargin: Theme.padLarge
            Layout.topMargin: Theme.gap
            spacing: Theme.gap
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.info.state === "archived" ? qsTr("Canal arquivado: só leitura.")
                    : root.ownerTurn ? qsTr("A vez é sua. Mencione @nome para passar a um agente.")
                    : root.info.state === "stopped" ? qsTr("Parado na vez de %1.").arg(root.info.turnName || qsTr("você"))
                    : qsTr("Com a vez: %1 (passagens %2 de %3)").arg(root.info.turnName).arg(root.info.handoffs).arg(root.info.maxHandoffs)
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
            AppButton {
                kind: "ghost"
                iconName: "file"
                implicitHeight: 30
                font.pixelSize: Theme.fontSmall
                text: qsTr("Arquivos (%1)").arg(root.shared.length)
                onClicked: root.filesOpen = !root.filesOpen
            }
        }

        // O manifesto dos arquivos: dono, destinatários, tamanho, tipo e SHA-256.
        ListView {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.padLarge
            Layout.rightMargin: Theme.padLarge
            Layout.preferredHeight: Math.min(contentHeight, 180)
            visible: root.filesOpen
            clip: true
            model: root.shared
            boundsBehavior: Flickable.StopAtBounds
            delegate: Column {
                id: fileRow
                required property var modelData
                width: ListView.view.width
                bottomPadding: 6
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    text: qsTr("%1 · %2 · %3").arg(fileRow.modelData.name).arg(root.sizeText(fileRow.modelData.size)).arg(fileRow.modelData.type)
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideMiddle
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    text: qsTr("de %1 para %2 · sha256 %3").arg(fileRow.modelData.owner).arg(fileRow.modelData.recipients.join(", ")).arg(fileRow.modelData.sha256.substring(0, 16))
                    color: Theme.faint
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideRight
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            implicitHeight: 1
            color: Theme.border
        }

        // O histórico comum.
        ListView {
            id: history
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: Theme.gap
            topMargin: Theme.pad
            bottomMargin: Theme.pad
            model: root.entries
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
            delegate: Item {
                id: entry
                required property var modelData
                readonly property bool fromOwner: modelData.author === "owner"
                readonly property bool fromZabot: modelData.author === "zabot"
                width: ListView.view.width
                implicitHeight: bubble.implicitHeight
                Rectangle {
                    id: bubble
                    x: entry.fromOwner ? entry.width - width - Theme.padLarge : Theme.padLarge
                    width: Math.min(entry.width - 2 * Theme.padLarge, Math.max(body.implicitWidth, head.implicitWidth) + 2 * Theme.pad)
                    implicitHeight: content.implicitHeight + 2 * Theme.gap
                    radius: Theme.radius
                    color: entry.fromOwner ? Theme.ownerBubble : entry.fromZabot ? "transparent" : Theme.surface
                    border.width: entry.fromZabot ? 1 : 0
                    border.color: Theme.border
                    Column {
                        id: content
                        x: Theme.pad
                        y: Theme.gap
                        width: bubble.width - 2 * Theme.pad
                        spacing: 2
                        Text {
                            id: head
                            textFormat: Text.PlainText
                            text: entry.modelData.kind === "handoff" ? qsTr("%1 passou a vez para %2").arg(entry.modelData.name).arg(entry.modelData.target || qsTr("você"))
                                : entry.modelData.kind === "mail" ? qsTr("%1 → %2 (mensagem direta)").arg(entry.modelData.name).arg(entry.modelData.target)
                                : entry.modelData.kind === "file" ? qsTr("%1 compartilhou um arquivo").arg(entry.modelData.name)
                                : entry.modelData.name
                            color: Theme.muted
                            font.pixelSize: Theme.fontCaption
                            font.weight: Font.DemiBold
                        }
                        Text {
                            id: body
                            // Texto de agente: sempre como texto puro, nunca como rich text.
                            textFormat: Text.PlainText
                            width: content.width
                            visible: text !== ""
                            text: entry.modelData.text
                            color: entry.fromZabot ? Theme.muted : Theme.text
                            font.pixelSize: Theme.fontChat
                            wrapMode: Text.Wrap
                        }
                        // DEC-270: responder a uma fala de agente leva a mensagem a ele.
                        Text {
                            textFormat: Text.PlainText
                            visible: root.ownerTurn && entry.modelData.author === "member" && entry.modelData.kind === "message"
                            text: root.replySeq === entry.modelData.seq ? qsTr("Respondendo") : qsTr("Responder")
                            color: Theme.accent
                            font.pixelSize: Theme.fontCaption
                            TapHandler {
                                cursorShape: Qt.PointingHandCursor
                                onTapped: {
                                    root.replySeq = entry.modelData.seq
                                    root.replyName = entry.modelData.name
                                    composer.forceActiveFocus()
                                }
                            }
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 64
                visible: history.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Escreva o que o canal deve fazer e mencione quem começa, como @nome.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
        }

        // A fala que a mensagem responde (DEC-270).
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.padLarge
            Layout.rightMargin: Theme.padLarge
            visible: root.replySeq >= 0 && root.ownerTurn
            spacing: Theme.gap
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: qsTr("Respondendo a %1").arg(root.replyName)
                color: Theme.muted
                font.pixelSize: Theme.fontCaption
            }
            IconButton {
                iconName: "close"
                tip: qsTr("Não responder")
                onClicked: root.replySeq = -1
            }
        }

        // O que o dono escreve.
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.padLarge
            Layout.topMargin: Theme.gap
            spacing: Theme.gap
            AppTextArea {
                id: composer
                Layout.fillWidth: true
                Layout.maximumHeight: 160
                enabled: root.ownerTurn
                placeholder: root.ownerTurn ? qsTr("Mensagem para o canal (@nome dá a vez)")
                           : root.info.state === "archived" ? qsTr("Canal arquivado")
                           : qsTr("Espere a vez voltar para você, ou pare o canal")
            }
            IconButton {
                iconName: "send"
                tip: qsTr("Enviar")
                enabled: root.ownerTurn && composer.text.trim() !== ""
                onClicked: {
                    if (!enabled)
                        return
                    if (root.replySeq >= 0)
                        Rooms.reply(root.roomId, root.replySeq, composer.text.trim())
                    else
                        Rooms.post(root.roomId, composer.text.trim())
                }
            }
        }
    }
}
