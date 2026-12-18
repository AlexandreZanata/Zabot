import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Um provedor: estado, o interruptor "usar" e, aberto, os modelos visíveis, o ambiente e o comando.
Rectangle {
    id: root
    property var info: ({})
    property bool isDefault: false
    property bool expanded: false
    /// Na página de detalhe (DEC-235): sem cabeçalho, sempre aberto.
    property bool detail: false
    readonly property bool open: expanded || detail

    readonly property bool ready: info.installed && info.trusted
    property int rev: 0
    readonly property var options: {
        rev
        return Bots.agentOptions(info.id)
    }
    readonly property int shownModels: options.models.filter(m => !m.hidden).length
    readonly property var sources: ({ builtin: "embutido", registry: "registro ACP", user_file: "arquivo do usuário" })

    Connections {
        target: Bots
        function onAgentOptionsChanged(agent) {
            if (agent === root.info.id)
                root.rev++
        }
    }

    implicitHeight: body.implicitHeight
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: Theme.border

    ColumnLayout {
        id: body
        width: parent.width
        spacing: 0

        // Cabeçalho: clicar abre os detalhes.
        AbstractButton {
            id: head
            visible: !root.detail
            Layout.fillWidth: true
            implicitHeight: 68
            hoverEnabled: true
            onClicked: root.expanded = !root.expanded
            Accessible.name: root.info.name
            background: Rectangle {
                radius: Theme.radius
                color: head.hovered ? Theme.raised : "transparent"
            }
            contentItem: RowLayout {
                spacing: Theme.pad
                Rectangle {
                    Layout.leftMargin: 14
                    implicitWidth: 40
                    implicitHeight: 40
                    radius: Theme.radiusSmall
                    color: Theme.sheet
                    opacity: root.info.installed ? 1 : 0.5
                    ProviderLogo {
                        anchors.centerIn: parent
                        agent: root.info.id
                        size: 22
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    RowLayout {
                        spacing: 8
                        Text {
                            textFormat: Text.PlainText
                            text: root.info.name
                            color: Theme.text
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.DemiBold
                        }
                        Chip {
                            visible: root.isDefault
                            text: qsTr("padrão")
                        }
                        Chip {
                            visible: !root.info.installed
                            tone: "warn"
                            text: qsTr("não instalado")
                        }
                        Chip {
                            visible: root.info.installed && !root.info.trusted
                            tone: "warn"
                            text: qsTr("aguarda confiança")
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                        text: !root.info.installed ? "O programa não foi encontrado neste computador."
                            : !root.info.trusted ? "Confirme que confia neste programa para usá-lo."
                            : root.options.probing ? "Lendo os modelos…"
                            : !root.options.known ? "Modelos ainda não lidos."
                            : root.options.models.length === 0 ? "Sem escolha de modelo."
                            : root.shownModels + " de " + root.options.models.length + " modelos no seletor"
                    }
                }
                AppSwitch {
                    visible: root.ready
                    checked: root.info.enabled
                    Accessible.name: "Usar " + root.info.name
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: checked ? "Aparece nos seletores" : "Fora dos seletores; os agentes que já o usam continuam funcionando"
                    onToggled: Bots.setAgentEnabled(root.info.id, checked)
                }
                Icon {
                    Layout.rightMargin: 14
                    name: "chevron-down"
                    size: 16
                    color: Theme.muted
                    rotation: root.expanded ? 180 : 0
                }
            }
        }

        ColumnLayout {
            visible: root.open
            Layout.fillWidth: true
            Layout.topMargin: root.detail ? 16 : 0
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.bottomMargin: 16
            spacing: Theme.gap

            Rectangle {
                visible: !root.detail
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.border
            }

            // Instalação e contas (DEC-114): carregadas só com o cartão aberto.
            Loader {
                Layout.fillWidth: true
                active: root.open && Setup.available
                visible: active
                sourceComponent: AgentSetupSection {
                    info: root.info
                }
            }

            // O que falta para usar.
            RowLayout {
                visible: !root.ready && !(Setup.available && !root.info.installed)
                Layout.fillWidth: true
                spacing: Theme.pad
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                    text: !root.info.installed ? "Instale o programa do provedor e clique em “Procurar de novo”."
                        : "O zabot vai executar este programa no seu computador, com acesso à pasta de trabalho de cada agente."
                }
                AppButton {
                    visible: root.info.installed && !root.info.trusted
                    kind: "primary"
                    text: qsTr("Confiar")
                    onClicked: Bots.trust(root.info.id)
                }
            }

            // Modelos.
            RowLayout {
                visible: root.ready
                Layout.fillWidth: true
                SectionLabel {
                    Layout.fillWidth: true
                    text: qsTr("Modelos no seletor")
                }
                AppButton {
                    kind: "ghost"
                    implicitHeight: 30
                    text: root.options.probing ? "Lendo…" : "Reler modelos"
                    iconName: "refresh"
                    enabled: !root.options.probing
                    onClicked: Bots.probe(root.info.id)
                }
            }
            Repeater {
                model: root.ready ? root.options.models : []
                RowLayout {
                    id: modelRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        RowLayout {
                            spacing: 8
                            Text {
                                textFormat: Text.PlainText
                                text: modelRow.modelData.name
                                color: modelRow.modelData.hidden ? Theme.faint : Theme.text
                                font.pixelSize: Theme.fontChat
                            }
                            Chip {
                                visible: modelRow.modelData.id === root.options.model
                                text: qsTr("padrão do provedor")
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: modelRow.modelData.description
                            textFormat: Text.PlainText
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    AppSwitch {
                        checked: !modelRow.modelData.hidden
                        Accessible.name: "Mostrar " + modelRow.modelData.name
                        onToggled: Bots.setModelHidden(root.info.id, modelRow.modelData.id, !checked)
                    }
                }
            }

            // Ambiente.
            SectionLabel {
                Layout.topMargin: Theme.gap
                visible: (root.info.env || []).length > 0
                text: qsTr("Variáveis de ambiente")
            }
            Repeater {
                model: root.info.env || []
                RowLayout {
                    id: envRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: envRow.modelData.name
                        color: Theme.text
                        font.family: Theme.mono
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                    Chip {
                        visible: envRow.modelData.secret
                        text: qsTr("segredo")
                    }
                    Chip {
                        tone: envRow.modelData.set ? "good" : "neutral"
                        text: envRow.modelData.set ? "definida" : "ausente"
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: (root.info.env || []).length > 0
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: qsTr("O zabot repassa ao provedor só estas variáveis do ambiente em que foi aberto. Os valores nunca são gravados nem mostrados.")
            }

            // Comando.
            SectionLabel {
                Layout.topMargin: Theme.gap
                text: qsTr("Como é iniciado")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                Text {
                    Layout.fillWidth: true
                    text: root.info.command || ""
                    textFormat: Text.PlainText
                    color: Theme.secondary
                    font.family: Theme.mono
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WrapAnywhere
                }
                Chip {
                    text: root.sources[root.info.source] || ""
                    visible: text !== ""
                }
            }
        }
    }
}
