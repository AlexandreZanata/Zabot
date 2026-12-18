import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Criação de um agente: o formulário no centro e sugestões prontas embaixo.
Item {
    id: root
    property bool saving: false
    // Número do pedido em andamento: outro save da mesma tela não confunde o aviso (auditoria 3.6 item 15).
    property int ticket: 0
    // `form` (o formulário) ou `describe` (criação por descrição, DEC-203).
    property string mode: "form"
    readonly property alias form: form
    signal created(string id)

    // As sugestões são os modelos de agente do catálogo da loja.
    readonly property var suggestions: Store.agents

    function start() {
        saving = false
        Bots.reloadAgents()
        form.reset()
        form.focusName()
    }

    function submit() {
        if (saving || !form.usable)
            return
        saving = true
        root.ticket = Bots.save(form.values(), true)
    }

    Connections {
        target: Bots
        enabled: root.saving
        function onSaved(id, ticket) {
            if (ticket !== root.ticket)
                return
            root.saving = false
            root.created(id)
        }
        function onFailed(message, ticket) {
            if (ticket !== root.ticket)
                return
            root.saving = false
        }
    }

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight + 48)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollIndicator.vertical: ScrollIndicator {}

        ColumnLayout {
            id: column
            width: parent.width
            height: Math.max(implicitHeight, scroll.height)
            spacing: 0

            Item {
                Layout.fillHeight: true
                Layout.minimumHeight: 24
            }

            SegmentedTabs {
                Layout.alignment: Qt.AlignHCenter
                Layout.bottomMargin: 20
                visible: Drafts.available
                tabs: [{ key: "form", title: qsTr("Formulário") },
                       { key: "describe", title: qsTr("Descrever o bot") }]
                current: root.mode
                onPicked: key => root.mode = key
            }

            BotForm {
                id: form
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: false
                Layout.preferredWidth: Math.min(525, root.width - 48)
                visible: root.mode === "form"
            }

            DraftPanel {
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: false
                Layout.preferredWidth: Math.min(640, root.width - 48)
                visible: root.mode === "describe"
                agent: form.agent
                model: form.model
                effort: form.effort
                onCreated: id => root.created(id)
                onChose: (agent, model, effort) => {
                    form.agent = agent
                    form.model = model
                    form.effort = effort
                }
            }

            AppButton {
                visible: root.mode === "form"
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: 20
                implicitHeight: 44
                leftPadding: 28
                rightPadding: 28
                kind: "primary"
                text: root.saving ? "Criando..." : "Criar agente"
                enabled: !root.saving && form.usable
                onClicked: root.submit()
            }

            Item {
                Layout.fillHeight: true
                Layout.minimumHeight: 32
            }

            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 30
                text: qsTr("Sugestões")
                color: Theme.muted
                font.pixelSize: Theme.fontChat
            }
            ListView {
                Layout.fillWidth: true
                Layout.topMargin: 12
                Layout.bottomMargin: 24
                Layout.preferredHeight: 138
                orientation: ListView.Horizontal
                leftMargin: 30
                rightMargin: 30
                spacing: 16
                clip: true
                model: root.suggestions
                boundsBehavior: Flickable.StopAtBounds
                delegate: AbstractButton {
                    id: card
                    required property var modelData
                    width: 320
                    height: ListView.view.height
                    hoverEnabled: true
                    onClicked: {
                        form.name = modelData.name
                        form.instruction = modelData.instruction
                        form.icon = modelData.icon
                        form.color = Avatars.nativeColor(modelData.icon)
                        form.colorChosen = false
                    }
                    background: Rectangle {
                        radius: Theme.radiusLarge
                        color: card.hovered ? Theme.surface : "transparent"
                        border.width: 1
                        border.color: Theme.border
                    }
                    contentItem: RowLayout {
                        spacing: 16
                        Avatar {
                            Layout.leftMargin: 12
                            size: 48
                            icon: card.modelData.icon || "flabot"
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.rightMargin: 12
                            spacing: 6
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: card.modelData.name
                                color: Theme.text
                                font.pixelSize: Theme.fontHeading
                                font.weight: Font.DemiBold
                                wrapMode: Text.Wrap
                            }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: card.modelData.summary || ""
                                color: Theme.muted
                                font.pixelSize: Theme.fontChat
                                wrapMode: Text.Wrap
                                maximumLineCount: 3
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }
    }
}
