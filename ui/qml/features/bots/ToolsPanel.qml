import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Painel da direita: atalhos do agente aberto (navegador, arquivos, tópicos, terminal e
// configurações). Cada atalho abre uma página própria, com volta.
Rectangle {
    id: root
    property var bot: ({})
    signal close

    // Largura ajustável (DEC-91): arraste a borda esquerda; duplo clique volta ao padrão. Fica no
    // estado da tela. `maxWidth` vem da janela, para a conversa nunca sumir.
    readonly property int defaultWidth: 380
    readonly property int minWidth: 300
    property int maxWidth: 900
    property int savedWidth: Ui.value("tools/width", defaultWidth)
    readonly property int panelWidth: Math.max(minWidth, Math.min(maxWidth, savedWidth))

    color: Theme.sidebar

    MouseArea {
        id: grip
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.leftMargin: -3
        width: 8
        z: 10
        hoverEnabled: true
        cursorShape: Qt.SizeHorCursor
        property real startX: 0
        property int startWidth: 0
        onPressed: mouse => {
            startX = mapToGlobal(mouse.x, 0).x
            startWidth = root.panelWidth
        }
        onPositionChanged: mouse => {
            if (pressed)
                root.savedWidth = Math.max(root.minWidth, Math.min(root.maxWidth, startWidth - (mapToGlobal(mouse.x, 0).x - startX)))
        }
        onReleased: Ui.setValue("tools/width", root.savedWidth)
        onDoubleClicked: {
            root.savedWidth = root.defaultWidth
            Ui.setValue("tools/width", root.savedWidth)
        }
    }

    Rectangle {
        anchors.left: parent.left
        width: grip.containsMouse || grip.pressed ? 2 : 1
        height: parent.height
        color: grip.containsMouse || grip.pressed ? Theme.accent : Theme.border
    }

    readonly property var entries: [
        { key: "browser", icon: "globe", title: qsTr("Navegador"), subtitle: App.webEngine ? "Navegar sem sair do zabot" : "Abrir um endereço no navegador do sistema" },
        { key: "files", icon: "folder", title: qsTr("Arquivos"), subtitle: qsTr("Ver e pré-visualizar a pasta de trabalho") },
        { key: "topics", icon: "topics", title: qsTr("Abrir Tópicos"), subtitle: qsTr("Conversas com este agente") },
        { key: "terminal", icon: "terminal", title: qsTr("Abrir Terminal"), subtitle: qsTr("O shell na pasta do agente, dentro do zabot") },
        { key: "settings", icon: "settings", title: qsTr("Configurações do agente"), subtitle: qsTr("Nome, função, aparência, modelo e esforço") }
    ]

    function open(key) {
        const page = { browser: browserPage, files: filesPage, topics: topicsPage, terminal: terminalPage, settings: settingsPage }[key]
        const entry = entries.find(e => e.key === key)
        stack.push(page, { title: entry ? entry.title : "" })
    }

    // Vai direto para uma página, de onde quer que o painel esteja.
    function show(key) {
        stack.pop(null, StackView.Immediate)
        open(key)
    }
    /// As rotinas do agente, dentro das configurações dele.
    function showRoutines() {
        show("settings")
        const page = stack.currentItem
        if (page && page.openRoutines)
            page.openRoutines()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            Layout.leftMargin: Theme.pad
            Layout.rightMargin: Theme.pad
            spacing: Theme.gap
            IconButton {
                visible: stack.depth > 1
                iconName: "back"
                tip: qsTr("Voltar")
                onClicked: stack.pop()
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: stack.depth > 1 ? 0 : 6
                text: stack.currentItem && stack.currentItem.title ? stack.currentItem.title : "Ferramentas"
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            IconButton {
                iconName: "close"
                tip: qsTr("Fechar painel")
                onClicked: root.close()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            height: 1
            color: Theme.border
        }

        StackView {
            id: stack
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            initialItem: home
        }
    }

    Component {
        id: home
        ListView {
            property string title: ""
            spacing: 2
            topMargin: Theme.gap
            leftMargin: Theme.gap
            rightMargin: Theme.gap
            model: root.entries
            delegate: ItemDelegate {
                id: entry
                required property var modelData
                width: ListView.view.width - 2 * Theme.gap
                implicitHeight: 60
                hoverEnabled: true
                onClicked: root.open(modelData.key)
                background: Rectangle {
                    radius: Theme.radius
                    color: entry.hovered ? Theme.raised : "transparent"
                }
                contentItem: RowLayout {
                    spacing: Theme.pad
                    Rectangle {
                        width: 36
                        height: 36
                        radius: Theme.radius
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.border
                        Icon {
                            anchors.centerIn: parent
                            name: entry.modelData.icon
                            size: 18
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            text: entry.modelData.title
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.Medium
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: entry.modelData.subtitle
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    Component {
        id: browserPage
        BrowserPanel {
            botId: root.bot.botId || ""
            bot: root.bot
        }
    }
    Component {
        id: filesPage
        FilesPanel {
            botId: root.bot.botId || ""
        }
    }
    Component {
        id: topicsPage
        TopicsPanel {}
    }
    Component {
        id: terminalPage
        TerminalPanel {
            botId: root.bot.botId || ""
        }
    }
    Component {
        id: settingsPage
        SettingsPanel {
            bot: root.bot
        }
    }
}
