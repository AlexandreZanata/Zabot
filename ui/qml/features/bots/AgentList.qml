import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Coluna dos agentes: busca, menu "+", abas e a lista com a prévia de cada conversa.
Item {
    id: root
    property string selected: ""
    signal select(string id)
    signal createBot
    signal newTopic(string id)
    signal editBot(string id)
    // Canais compartilhados (DEC-180): o canal aberto, abrir um e criar um.
    property string selectedRoom: ""
    signal selectRoom(string id)
    signal createRoom
    /// "Gerenciar Contas…" no painel de uso (DEC-228).
    signal manageAccounts
    readonly property var openRooms: {
        Rooms.revision
        return Rooms.rooms().filter(r => r.state !== "archived")
    }

    // O menu do botão direito, um só para a lista: `target` é a linha clicada.
    AppMenu {
        id: rowMenu
        property var target: ({})
        implicitWidth: 260
        AppMenuItem {
            text: rowMenu.target.pinned ? "Desafixar" : "Fixar no topo"
            iconName: "pin"
            onTriggered: Bots.setPinned(rowMenu.target.botId, !rowMenu.target.pinned)
        }
        AppMenuItem {
            text: rowMenu.target.unread ? "Marcar como lida" : "Marcar como não lida"
            iconName: "chat"
            onTriggered: Bots.setUnread(rowMenu.target.botId, !rowMenu.target.unread)
        }
        AppMenuItem {
            text: rowMenu.target.muted ? "Reativar avisos" : "Silenciar"
            iconName: "bell-off"
            onTriggered: Bots.setMuted(rowMenu.target.botId, !rowMenu.target.muted)
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: qsTr("Novo tópico")
            iconName: "plus"
            hint: qsTr("Ctrl+T")
            enabled: rowMenu.target.status !== "invalid"
            onTriggered: root.newTopic(rowMenu.target.botId)
        }
        AppMenuItem {
            text: qsTr("Editar agente")
            iconName: "edit"
            onTriggered: root.editBot(rowMenu.target.botId)
        }
        AppMenuItem {
            text: qsTr("Duplicar agente")
            iconName: "copy"
            enabled: rowMenu.target.status !== "invalid"
            onTriggered: Bots.duplicate(rowMenu.target.botId)
        }
        AppMenuItem {
            text: qsTr("Abrir a pasta de trabalho")
            iconName: "folder"
            onTriggered: Qt.openUrlExternally(Bots.workdir(rowMenu.target.botId))
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: rowMenu.target.hidden ? "Mostrar na lista" : "Ocultar agente"
            iconName: "eye-off"
            onTriggered: Bots.setHidden(rowMenu.target.botId, !rowMenu.target.hidden)
        }
        AppMenuItem {
            text: qsTr("Excluir agente")
            iconName: "trash"
            onTriggered: removeDialog.ask({ id: rowMenu.target.botId, name: rowMenu.target.name })
        }
    }

    ConfirmDialog {
        id: removeDialog
        heading: "Excluir " + (payload ? payload.name : "") + "?"
        message: qsTr("As conversas e as memórias deste agente são apagadas. A definição vai para a lixeira dos agentes e a pasta de trabalho continua no disco.")
        confirmText: qsTr("Excluir")
        destructive: true
        onConfirmed: data => Bots.remove(data.id)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            Layout.bottomMargin: 0
            spacing: 8

            // Busca, com o filtro dentro do campo.
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 40
                radius: 20
                color: Theme.surface
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 6
                    spacing: 8
                    Icon {
                        name: "search"
                        size: 18
                        color: Theme.muted
                    }
                    TextField {
                        id: search
                        Layout.fillWidth: true
                        placeholderText: qsTr("Buscar")
                        placeholderTextColor: Theme.muted
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                        background: null
                        padding: 0
                        onTextChanged: Bots.search = text
                        Keys.onEscapePressed: text = ""
                    }
                    IconButton {
                        id: filterButton
                        iconName: "filter"
                        tip: qsTr("Filtrar")
                        corner: 16
                        active: Bots.busyOnly
                        tint: Bots.busyOnly ? Theme.unread : Theme.muted
                        onClicked: filterMenu.popup(filterButton, 0, filterButton.height + 6)
                        AppMenu {
                            id: filterMenu
                            AppMenuItem {
                                text: qsTr("Todos os agentes")
                                chosen: !Bots.busyOnly
                                onTriggered: Bots.busyOnly = false
                            }
                            AppMenuItem {
                                text: qsTr("Respondendo agora")
                                chosen: Bots.busyOnly
                                onTriggered: Bots.busyOnly = true
                            }
                            AppMenuSeparator {
                                visible: Bots.hiddenCount > 0
                                height: visible ? implicitHeight : 0
                            }
                            AppMenuItem {
                                visible: Bots.hiddenCount > 0
                                height: visible ? implicitHeight : 0
                                text: qsTr("Mostrar ocultos")
                                hint: Bots.hiddenCount
                                chosen: Bots.showHidden
                                onTriggered: Bots.showHidden = !Bots.showHidden
                            }
                        }
                    }
                }
            }

            AbstractButton {
                id: plus
                implicitWidth: 40
                implicitHeight: 40
                hoverEnabled: true
                // Só "Novo agente": as opções "em breve" saíram (auditoria 8 item 19).
                Accessible.name: qsTr("Novo agente")
                ToolTip.visible: hovered
                ToolTip.text: qsTr("Novo agente (Ctrl+N)")
                // Com os canais (DEC-180), o "+" pergunta: agente ou canal.
                onClicked: Rooms.present ? plusMenu.popup(plus, 0, plus.height + 6) : root.createBot()
                AppMenu {
                    id: plusMenu
                    AppMenuItem {
                        iconName: "bot"
                        text: qsTr("Novo agente")
                        onTriggered: root.createBot()
                    }
                    AppMenuItem {
                        iconName: "channel"
                        text: qsTr("Novo canal")
                        onTriggered: root.createRoom()
                    }
                }
                background: Rectangle {
                    radius: 20
                    color: plus.down ? Theme.primaryDown : plus.hovered ? Theme.primaryHover : Theme.primary
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: "plus"
                        size: 20
                        color: Theme.primaryText
                    }
                }
            }
        }

        // Abas e ordem.
        Item {
            Layout.fillWidth: true
            Layout.topMargin: 12
            implicitHeight: 34

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.bottom: parent.bottom
                Repeater {
                    model: [
                        { label: qsTr("Todos"), unread: false },
                        { label: qsTr("Não lidas"), unread: true }
                    ]
                    AbstractButton {
                        id: tab
                        required property var modelData
                        readonly property bool current: Bots.unreadOnly === modelData.unread
                        implicitHeight: 34
                        leftPadding: 7
                        rightPadding: 7
                        hoverEnabled: true
                        onClicked: Bots.unreadOnly = modelData.unread
                        background: Item {
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                height: 2
                                color: Theme.text
                                visible: tab.current
                            }
                        }
                        contentItem: Row {
                            spacing: 6
                            Text {
                                textFormat: Text.PlainText
                                anchors.verticalCenter: parent.verticalCenter
                                text: tab.modelData.label
                                color: tab.current ? Theme.text : tab.hovered ? Theme.secondary : Theme.muted
                                font.pixelSize: Theme.fontChat
                                font.weight: tab.current ? Font.DemiBold : Font.Normal
                            }
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: tab.modelData.unread && Bots.unreadCount > 0
                                width: Math.max(18, count.implicitWidth + 10)
                                height: 18
                                radius: 9
                                color: Theme.unread
                                Text {
                                    textFormat: Text.PlainText
                                    id: count
                                    anchors.centerIn: parent
                                    text: Bots.unreadCount
                                    color: Theme.textOnUnread
                                    font.pixelSize: Theme.fontTiny
                                    font.weight: Font.Bold
                                }
                            }
                        }
                    }
                }
            }
            IconButton {
                id: sortButton
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                iconName: "sliders"
                tip: qsTr("Ordenar")
                onClicked: sortMenu.popup(sortButton, sortButton.width - sortMenu.width, sortButton.height + 6)
                AppMenu {
                    id: sortMenu
                    AppMenuItem {
                        text: qsTr("Conversa mais recente")
                        chosen: Bots.sort === "recent"
                        onTriggered: Bots.sort = "recent"
                    }
                    AppMenuItem {
                        text: qsTr("Nome")
                        chosen: Bots.sort === "name"
                        onTriggered: Bots.sort = "name"
                    }
                }
            }
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.border
                z: -1
            }
        }

        // Os canais abertos, acima dos agentes.
        Column {
            Layout.fillWidth: true
            Layout.topMargin: 8
            visible: root.openRooms.length > 0
            spacing: 2
            Text {
                textFormat: Text.PlainText
                leftPadding: 10
                text: qsTr("Canais")
                color: Theme.faint
                font.pixelSize: Theme.fontCaption
                font.weight: Font.DemiBold
            }
            Repeater {
                model: root.openRooms
                AbstractButton {
                    id: roomRow
                    required property var modelData
                    readonly property bool current: root.selectedRoom === modelData.id
                    width: parent ? parent.width : 0
                    implicitHeight: 44
                    hoverEnabled: true
                    Accessible.name: qsTr("Canal %1").arg(modelData.title)
                    onClicked: root.selectRoom(modelData.id)
                    background: Rectangle {
                        radius: Theme.radius
                        color: roomRow.current ? Theme.pressed : roomRow.hovered ? Theme.hover : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        Icon {
                            Layout.leftMargin: 10
                            name: "channel"
                            size: 18
                            color: Theme.secondary
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: roomRow.modelData.title
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.rightMargin: 10
                            text: roomRow.modelData.state === "stopped" ? qsTr("parado")
                                : roomRow.modelData.turnName !== "" ? roomRow.modelData.turnName
                                : qsTr("%1 agentes").arg(roomRow.modelData.members)
                            color: roomRow.modelData.busy ? Theme.unread : Theme.faint
                            font.pixelSize: Theme.fontCaption
                        }
                    }
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 8
            clip: true
            spacing: 4
            model: Bots
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}

            delegate: AbstractButton {
                id: item
                required property string botId
                required property string name
                required property string color
                required property string avatarIcon
                required property string status
                required property string reason
                required property string preview
                required property string time
                required property bool busy
                required property bool unread
                required property bool pinned
                required property bool muted
                required property bool hidden
                readonly property bool current: root.selected === botId
                /// Pedidos de aprovação deste agente esperando o dono (DEC-132).
                readonly property int approvals: Approvals.pending.filter(a => a.bot === item.botId).length
                opacity: hidden ? 0.55 : 1
                Accessible.role: Accessible.ListItem
                Accessible.name: item.name + (item.busy ? ", trabalhando" : "")
                                 + (item.approvals > 0 ? ", " + item.approvals + " aprovação pendente" : "")
                                 + (item.unread && !item.muted ? ", mensagens novas" : "")
                Accessible.description: item.status === "invalid" ? item.reason : item.preview

                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: {
                        rowMenu.target = {
                            botId: item.botId, name: item.name, status: item.status, unread: item.unread,
                            pinned: item.pinned, muted: item.muted, hidden: item.hidden
                        }
                        rowMenu.popup()
                    }
                }
                Keys.onMenuPressed: {
                    rowMenu.target = {
                        botId: botId, name: name, status: status, unread: unread,
                        pinned: pinned, muted: muted, hidden: hidden
                    }
                    rowMenu.popup(item, 24, height - 8)
                }

                width: ListView.view.width
                implicitHeight: 76
                hoverEnabled: true
                onClicked: root.select(botId)

                background: Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: 5
                    anchors.rightMargin: 5
                    radius: Theme.radius
                    color: item.current ? Theme.surface : item.hovered ? Theme.sheet : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 12
                    Item {
                        Layout.leftMargin: 16
                        implicitWidth: 52
                        implicitHeight: 52
                        Avatar {
                            anchors.fill: parent
                            size: 52
                            icon: item.avatarIcon
                            color: item.color
                            blinking: item.current
                        }
                        Rectangle {
                            visible: item.busy
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.rightMargin: -6
                            anchors.bottomMargin: -2
                            width: dots.implicitWidth + 10
                            height: 14
                            radius: 7
                            color: item.current ? Theme.surface : Theme.bg
                            TypingDots {
                                id: dots
                                anchors.centerIn: parent
                                dot: 4
                                color: Theme.unread
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.rightMargin: 16
                        spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: item.name
                                color: Theme.text
                                font.pixelSize: Theme.fontTitle
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                visible: item.approvals > 0
                                implicitWidth: Math.max(18, approvalCount.implicitWidth + 10)
                                implicitHeight: 18
                                radius: 9
                                color: Theme.warning
                                Text {
                                    id: approvalCount
                                    anchors.centerIn: parent
                                    textFormat: Text.PlainText
                                    text: String(item.approvals)
                                    color: Theme.accentText
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: Font.DemiBold
                                }
                            }
                            Icon {
                                visible: item.muted
                                name: "bell-off"
                                size: 14
                                color: Theme.faint
                            }
                            Icon {
                                visible: item.pinned
                                name: "pin"
                                size: 14
                                color: Theme.faint
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: item.time
                                color: item.unread && !item.muted ? Theme.unread : Theme.muted
                                font.pixelSize: Theme.fontBody
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                Layout.fillWidth: true
                                text: item.status === "invalid" ? item.reason
                                    : item.preview !== "" ? item.preview
                                    : item.busy ? "Iniciando a conversa…" : "Sem mensagens ainda"
                                color: item.status === "invalid" ? Theme.danger : Theme.muted
                                font.pixelSize: Theme.fontChat
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                maximumLineCount: 1
                            }
                            Rectangle {
                                visible: item.unread
                                width: 10
                                height: 10
                                radius: 5
                                color: item.muted ? Theme.faint : Theme.unread
                            }
                        }
                    }
                }
            }

            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 48
                visible: list.count === 0 && Bots.total > 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: Bots.unreadOnly ? "Nenhuma conversa não lida." : "Nenhum agente encontrado."
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
        }

        // Uso dos provedores (DEC-228): some sem monitor ou sem provedor conectado.
        UsageBar {
            Layout.fillWidth: true
            onManageAccounts: root.manageAccounts()
        }
    }
}
