import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Runtimes gerenciados e modelos locais (DEC-200): a versão de cada agente que o zabot instala
// na própria pasta (sem tocar na instalação do sistema), a precedência sobre o PATH, a
// atualização automática e os servidores Ollama e LM Studio deste computador.
ColumnLayout {
    id: root
    spacing: Theme.gap
    visible: Runtimes.available
    property string failure: ""

    Component.onCompleted: Runtimes.detectLocal()

    Connections {
        target: Runtimes
        function onFinished(agent, ok, message) {
            root.failure = ok ? "" : message
        }
        function onFailed(message) {
            root.failure = message
        }
    }

    SectionLabel {
        Layout.topMargin: Theme.pad
        text: qsTr("Versões gerenciadas pelo zabot")
    }
    Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.muted
        font.pixelSize: Theme.fontSmall
        text: qsTr("O zabot pode baixar o adaptador de cada agente para a pasta dele, com a versão e o hash travados. A instalação do sistema não muda. Precisa do Node.js.")
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: prefs.implicitHeight + 24
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
        ColumnLayout {
            id: prefs
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 16
            anchors.rightMargin: 12
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    text: qsTr("Usar a versão do zabot antes da do PATH")
                }
                Switch {
                    checked: Runtimes.managedFirst
                    onToggled: Runtimes.setManagedFirst(checked)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    text: qsTr("Atualizar sozinho (confere de hora em hora)")
                }
                Switch {
                    checked: Runtimes.autoUpdate
                    onToggled: Runtimes.setAutoUpdate(checked)
                }
            }
        }
    }

    Repeater {
        model: Runtimes.runtimes
        Rectangle {
            id: card
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: row.implicitHeight + 24
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            RowLayout {
                id: row
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 16
                anchors.rightMargin: 12
                spacing: Theme.pad
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: card.modelData.agent + "  ·  " + card.modelData.package
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        elide: Text.ElideRight
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: card.modelData.error !== "" ? Theme.warning : Theme.muted
                        font.pixelSize: Theme.fontSmall
                        text: card.modelData.busy ? qsTr("Instalando…")
                            : card.modelData.error !== "" ? card.modelData.error
                            : card.modelData.installed
                                ? qsTr("Versão %1").arg(card.modelData.version)
                                  + (card.modelData.updateAvailable ? qsTr(" · nova: %1").arg(card.modelData.latest) : "")
                            : qsTr("Não instalado pelo zabot")
                    }
                }
                AppButton {
                    visible: card.modelData.busy
                    text: qsTr("Cancelar")
                    onClicked: Runtimes.cancel(card.modelData.agent)
                }
                AppButton {
                    visible: !card.modelData.busy && !card.modelData.installed
                    kind: "primary"
                    text: qsTr("Instalar")
                    onClicked: Runtimes.install(card.modelData.agent)
                }
                AppButton {
                    visible: !card.modelData.busy && card.modelData.updateAvailable
                    kind: "primary"
                    text: qsTr("Atualizar")
                    onClicked: Runtimes.update(card.modelData.agent)
                }
                AppButton {
                    visible: !card.modelData.busy && card.modelData.installed
                    text: qsTr("Remover")
                    onClicked: confirmRemoval.ask({ agent: card.modelData.agent })
                }
            }
        }
    }

    RowLayout {
        spacing: Theme.gap
        AppButton {
            text: qsTr("Conferir versões agora")
            iconName: "refresh"
            onClicked: Runtimes.checkNow()
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: root.failure !== ""
            wrapMode: Text.Wrap
            color: Theme.danger
            font.pixelSize: Theme.fontSmall
            text: root.failure
        }
    }

    ConfirmDialog {
        id: confirmRemoval
        heading: qsTr("Remover a versão do zabot?")
        message: qsTr("O agente volta a usar o programa do PATH, se houver. Você pode instalar de novo depois.")
        confirmText: qsTr("Remover")
        destructive: true
        onConfirmed: payload => Runtimes.remove(payload.agent)
    }

    // --- Modelos locais ------------------------------------------------------------------------
    SectionLabel {
        Layout.topMargin: Theme.pad
        text: qsTr("Modelos locais")
    }
    RowLayout {
        Layout.fillWidth: true
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Ollama e LM Studio rodando neste computador, nas portas padrão. Só %1 sabe usá-los; os modelos ficam na sua máquina.").arg(Runtimes.localAgents.join(", "))
        }
        AppButton {
            text: Runtimes.detecting ? qsTr("Procurando…") : qsTr("Procurar")
            enabled: !Runtimes.detecting
            iconName: "refresh"
            onClicked: Runtimes.detectLocal()
        }
    }
    Repeater {
        model: Runtimes.localServers
        Rectangle {
            id: server
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: serverBody.implicitHeight + 24
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            ColumnLayout {
                id: serverBody
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 16
                anchors.rightMargin: 12
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: server.modelData.name
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                    Chip {
                        text: server.modelData.reachable ? qsTr("Rodando") : qsTr("Não encontrado")
                        tone: server.modelData.reachable ? "good" : "neutral"
                    }
                }
                Repeater {
                    model: server.modelData.reachable ? server.modelData.models : []
                    RowLayout {
                        id: modelRow
                        required property string modelData
                        Layout.fillWidth: true
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: modelRow.modelData
                            color: Theme.secondary
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                        Repeater {
                            model: Runtimes.localAgents
                            AppButton {
                                id: useButton
                                required property string modelData
                                text: qsTr("Usar com %1").arg(modelData)
                                onClicked: {
                                    envText.text = Runtimes.localEnvironment(useButton.modelData, server.modelData.kind, modelRow.modelData)
                                    envText.visible = envText.text !== ""
                                }
                            }
                        }
                    }
                }
                TextEdit {
                    id: envText
                    Layout.fillWidth: true
                    visible: false
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    color: Theme.text
                    font.family: "zabot mono"
                    font.pixelSize: Theme.fontSmall
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: envText.visible
                    wrapMode: Text.Wrap
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("Defina estas variáveis no ambiente em que o zabot roda (por exemplo, no perfil do shell), toque em Procurar de novo no topo e abra uma conversa nova com o agente.")
                }
            }
        }
    }
}
