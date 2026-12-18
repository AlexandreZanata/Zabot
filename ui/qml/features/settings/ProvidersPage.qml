import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Provedores (DEC-235): o padrão dos agentes novos e a lista dos agentes ACP, em "Conectados" e
// "Outros provedores", com busca. Clicar numa linha abre a página do provedor, onde ele é baixado,
// confiado e configurado.
Item {
    id: root

    /// O provedor aberto; vazio mostra a lista.
    property string openId: ""
    property string query: ""

    readonly property var choice: Bots.defaultChoice
    readonly property var matching: {
        const q = query.trim().toLowerCase()
        return Bots.agents.filter(a => q === "" || a.name.toLowerCase().indexOf(q) >= 0
                                  || a.id.toLowerCase().indexOf(q) >= 0)
    }
    readonly property var connected: matching.filter(a => a.installed && a.trusted)
    readonly property var others: matching.filter(a => !(a.installed && a.trusted))
    readonly property var opened: {
        const list = Bots.agents
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === openId)
                return list[i]
        }
        return null
    }

    Loader {
        anchors.fill: parent
        active: root.opened !== null
        visible: active
        sourceComponent: ProviderDetail {
            info: root.opened
            isDefault: root.opened !== null && root.opened.id === root.choice.agent
            onBack: root.openId = ""
        }
    }

    Flickable {
        id: list
        anchors.fill: parent
        visible: root.opened === null
        contentWidth: width
        contentHeight: column.implicitHeight + 64
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        ColumnLayout {
            id: column
            x: Math.max(32, (list.width - width) / 2)
            y: 32
            width: Math.min(820, list.width - 64)
            spacing: Theme.pad

            PageHeader {
                Layout.fillWidth: true
                heading: qsTr("Provedores")
                subtitle: qsTr("Os agentes deste computador. Baixe o que falta e, se quiser, separe mais de uma conta por provedor; o login e a cobrança continuam sendo os de cada provedor.")
                AppButton {
                    // Enquanto o PATH é varrido fora da janela (auditoria 8 item 21).
                    text: Bots.agentsLoading ? qsTr("Procurando…") : qsTr("Procurar de novo")
                    enabled: !Bots.agentsLoading
                    iconName: "refresh"
                    onClicked: {
                        Bots.reloadAgents()
                        Bots.probeMissing()
                    }
                }
            }

            // Provedor padrão.
            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: Theme.gap
                implicitHeight: 68
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 12
                    spacing: Theme.pad
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("Provedor padrão")
                            color: Theme.text
                            font.pixelSize: Theme.fontChat
                            font.weight: Font.Medium
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: root.choice.agent === "" ? qsTr("Nenhum provedor pronto para uso.")
                                : qsTr("Os agentes novos começam com este provedor e modelo.")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    ModelButton {
                        visible: root.choice.agent !== ""
                        agent: root.choice.agent
                        model: root.choice.model
                        effort: root.choice.effort
                        onPicked: (agent, model, effort) => Bots.setDefaultChoice(agent, model, effort)
                    }
                }
            }

            // Conectados + busca.
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: Theme.pad
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Conectados")
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.DemiBold
                }
                AppTextField {
                    id: search
                    Layout.preferredWidth: 240
                    placeholderText: qsTr("Buscar provedores")
                    leftPadding: 32
                    onTextChanged: root.query = text
                    Icon {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: "search"
                        size: 14
                        color: Theme.muted
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: connectedColumn.implicitHeight
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                ColumnLayout {
                    id: connectedColumn
                    width: parent.width
                    spacing: 0
                    Repeater {
                        model: root.connected
                        ProviderRow {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            info: modelData
                            last: index === root.connected.length - 1
                            onOpen: id => root.openId = id
                        }
                    }
                    Text {
                        visible: root.connected.length === 0
                        Layout.fillWidth: true
                        Layout.margins: 18
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: root.query !== "" ? qsTr("Nenhum provedor conectado com esse nome.")
                            : qsTr("Nenhum provedor conectado ainda. Baixe um abaixo.")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                }
            }

            // Outros.
            Text {
                Layout.topMargin: Theme.pad
                visible: root.others.length > 0
                textFormat: Text.PlainText
                text: qsTr("Outros provedores")
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.DemiBold
            }
            Rectangle {
                Layout.fillWidth: true
                visible: root.others.length > 0
                implicitHeight: othersColumn.implicitHeight
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                ColumnLayout {
                    id: othersColumn
                    width: parent.width
                    spacing: 0
                    Repeater {
                        model: root.others
                        ProviderRow {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            info: modelData
                            last: index === root.others.length - 1
                            onOpen: id => root.openId = id
                        }
                    }
                }
            }

            RuntimesSection {
                Layout.fillWidth: true
            }

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.topMargin: Theme.pad
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: qsTr("Para acrescentar um provedor que não está na lista, descreva-o em agents.json na pasta de configuração do zabot. Um provedor novo só roda depois de você marcá-lo como de confiança.")
            }
        }
    }
}
