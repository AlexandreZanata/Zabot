import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Os apps (conectores) que o agente aberto pode usar, na conversa e nas rotinas. Conectar um app é
// na Loja; aqui o dono só diz se este agente o enxerga.
Item {
    id: root
    property string title: "Apps"
    property string botId: ""
    readonly property var allowed: {
        Bots.revision
        return Bots.bot(botId).connectors || []
    }
    readonly property var apps: {
        Connectors.revision
        return Connectors.all()
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Theme.gap

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                Layout.bottomMargin: 0
                wrapMode: Text.Wrap
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                text: qsTr("Os apps que este agente pode usar, na conversa e nas rotinas. Um app só aparece para os agentes liberados. A mudança vale a partir da próxima conversa ou execução.")
            }
            Text {
                textFormat: Text.PlainText
                visible: !Connectors.available
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                wrapMode: Text.Wrap
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
                text: qsTr("Este zabot subiu sem a ponte de ferramentas: não há como ligar apps agora.")
            }
            Text {
                textFormat: Text.PlainText
                visible: Connectors.available && root.apps.length === 0
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontBody
                text: qsTr("Nenhum app no catálogo.")
            }
            SettingCard {
                visible: root.apps.length > 0
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Repeater {
                    model: root.apps
                    ColumnLayout {
                        id: app
                        required property var modelData
                        required property int index
                        readonly property bool on: root.allowed.indexOf(modelData.id) >= 0
                        Layout.fillWidth: true
                        spacing: 0
                        SettingDivider {
                            visible: app.index > 0
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: Theme.pad
                            spacing: Theme.pad
                            Icon {
                                name: "logo-" + (app.modelData.icon || "agent")
                                color: Theme.brand(app.modelData.icon || "agent")
                                size: 22
                                opacity: app.modelData.connected ? 1 : 0.5
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    Layout.fillWidth: true
                                    text: app.modelData.name
                                    textFormat: Text.PlainText
                                    color: Theme.text
                                    font.pixelSize: Theme.fontChat
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: !app.modelData.connected ? "Não conectado: conecte na Loja"
                                        : !app.modelData.enabled ? "Conectado, mas desligado na Loja"
                                        : app.modelData.tagline
                                    textFormat: Text.PlainText
                                    color: app.modelData.connected && app.modelData.enabled ? Theme.muted : Theme.warning
                                    font.pixelSize: Theme.fontSmall
                                    wrapMode: Text.Wrap
                                }
                            }
                            Switch {
                                checked: app.on
                                // Tirar o acesso sempre pode; liberar, só com o app conectado.
                                enabled: app.on || app.modelData.connected
                                Accessible.name: "Liberar " + app.modelData.name
                                onToggled: Connectors.setAgent(app.modelData.id, root.botId, checked)
                            }
                        }
                    }
                }
            }
            Item {
                Layout.preferredHeight: Theme.pad
            }
        }
    }
}
