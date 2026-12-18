import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import Zabot

// Barra do topo: recolher a lista, as abas do agente aberto (ou "Novo agente"), o seletor de modelo
// e o painel de ferramentas.
Item {
    id: root
    property var bot: ({})
    property bool creating: false
    property bool canCancel: true
    property var draft: null
    property int listWidth: 320
    property bool listOpen: true
    property bool toolsOpen: false
    // Abas abertas (`{id, title, busy, waiting}`), todos os tópicos do agente e o tópico à mostra.
    property var tabs: []
    property var topics: []
    property string topic: ""
    signal toggleList
    signal toggleTools
    signal cancelCreate
    signal newTopic
    signal selectTopic(string id)
    signal closeTab(string id)
    signal modelPicked(string agent, string model, string effort)

    readonly property bool hasBot: !creating && bot.botId !== undefined
    implicitHeight: 46

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            Layout.preferredWidth: root.listOpen ? root.listWidth : 48
            Layout.fillHeight: true
            IconButton {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                iconName: "sidebar"
                tip: root.listOpen ? "Recolher a lista" : "Mostrar a lista"
                onClicked: root.toggleList()
            }
        }

        // Criação: uma aba só, com o rascunho do avatar.
        TopicTab {
            Layout.alignment: Qt.AlignBottom
            Layout.leftMargin: 8
            visible: root.creating
            main: true
            selected: true
            title: qsTr("Novo agente")
            avatarIcon: root.draft ? root.draft.icon : "flabot"
            avatarColor: root.draft ? root.draft.color : ""
        }

        // Abas do agente aberto: a conversa principal e os tópicos abertos ao lado.
        ListView {
            id: strip
            Layout.alignment: Qt.AlignBottom
            Layout.leftMargin: 8
            Layout.preferredWidth: Math.min(contentWidth, Math.max(160, root.width - (root.listOpen ? root.listWidth : 48) - 460))
            Layout.preferredHeight: 36
            visible: root.hasBot
            orientation: ListView.Horizontal
            spacing: 2
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.hasBot ? root.tabs : []
            delegate: TopicTab {
                required property var modelData
                required property int index
                main: index === 0
                selected: modelData.id === root.topic
                busy: modelData.busy
                waiting: modelData.waiting
                title: index === 0 ? (root.bot.name || "") : modelData.title
                avatarIcon: root.bot.icon || "flabot"
                avatarColor: root.bot.color || ""
                onClicked: root.selectTopic(modelData.id)
                onClosed: root.closeTab(modelData.id)
            }
        }
        IconButton {
            Layout.leftMargin: 6
            visible: root.hasBot
            iconName: "plus"
            tip: qsTr("Novo tópico em outra aba (Ctrl+T)")
            onClicked: root.newTopic()
        }
        IconButton {
            id: allTopics
            visible: root.hasBot && root.topics.length > 1
            iconName: "chevron-down"
            tip: qsTr("Todos os tópicos deste agente")
            active: topicsMenu.opened
            onClicked: topicsMenu.popup(allTopics, 0, allTopics.height + 4)
            AppMenu {
                id: topicsMenu
                implicitWidth: 320
                Instantiator {
                    model: topicsMenu.opened ? root.topics : []
                    delegate: AppMenuItem {
                        required property var modelData
                        text: modelData.title !== "" ? modelData.title : "Novo tópico"
                        hint: modelData.updated
                        chosen: modelData.id === root.topic
                        onTriggered: root.selectTopic(modelData.id)
                    }
                    onObjectAdded: (index, object) => topicsMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => topicsMenu.removeItem(object)
                }
            }
        }

        Item {
            Layout.fillWidth: true
        }

        AppButton {
            visible: root.creating && root.canCancel
            Layout.rightMargin: 12
            kind: "ghost"
            text: qsTr("Cancelar")
            font.weight: Font.Medium
            onClicked: root.cancelCreate()
        }
        ModelButton {
            visible: root.hasBot
            agent: root.bot.agent || ""
            model: root.bot.model || ""
            effort: root.bot.effort || ""
            onPicked: (agent, model, effort) => root.modelPicked(agent, model, effort)
        }
        // Mensagens fixadas da conversa (DEC-175).
        PinnedButton {
            visible: root.hasBot
            Layout.leftMargin: 8
        }
        IconButton {
            visible: root.hasBot
            Layout.leftMargin: 8
            Layout.rightMargin: 12
            iconName: "panel"
            tip: root.toolsOpen ? "Fechar o painel" : "Abrir o painel do agente"
            active: root.toolsOpen
            onClicked: root.toggleTools()
        }
    }
}
