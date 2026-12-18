import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Primeiros passos (auditoria de 2026-12-04, seção 8 item 20; DEC-165): no primeiro uso, um cartão
// com o que falta para o zabot servir: um provedor pronto, o primeiro agente, a primeira conversa e
// onde ficam as rotinas. Cada passo se marca sozinho pelos dados; "Concluir" (ou fechar) não volta
// a mostrar.
Rectangle {
    id: root
    /// Ir às configurações dos provedores, criar um agente, abrir a loja.
    signal openProviders
    signal createAgent
    signal openStore

    readonly property bool providerReady: Bots.agents.some(a => a.installed && a.trusted && a.enabled)
    readonly property bool hasAgent: Bots.total > 0
    readonly property bool talked: {
        Bots.revision
        return Bots.everyone().some(b => (b.preview || "") !== "")
    }
    readonly property var steps: [
        { done: root.providerReady, title: qsTr("Deixar um provedor pronto"),
          detail: Bots.agentsLoading ? qsTr("Procurando os programas instalados…")
                                     : qsTr("Instale e confie em Claude Code, Codex, Gemini ou Qwen Code."),
          action: qsTr("Provedores"), go: "providers" },
        { done: root.hasAgent, title: qsTr("Criar o primeiro agente"),
          detail: qsTr("Um nome, uma função e o modelo que responde."), action: qsTr("Criar"), go: "create" },
        { done: root.talked, title: qsTr("Mandar a primeira mensagem"),
          detail: qsTr("Peça algo ao agente na conversa."), action: "", go: "" },
        { done: false, title: qsTr("Conhecer a loja"),
          detail: qsTr("Agentes prontos, apps para conectar e habilidades."), action: qsTr("Abrir a loja"), go: "store" }
    ]

    implicitHeight: column.implicitHeight + 32
    radius: Theme.radiusLarge
    color: Theme.raised
    border.width: 1
    border.color: Theme.borderStrong
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Primeiros passos")

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 16
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Primeiros passos")
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
            }
            IconButton {
                iconName: "close"
                tip: qsTr("Não mostrar mais")
                Accessible.name: tip
                onClicked: App.setOnboarded(true)
            }
        }
        Repeater {
            model: root.steps
            delegate: RowLayout {
                id: step
                required property var modelData
                Layout.fillWidth: true
                spacing: 10
                Accessible.role: Accessible.CheckBox
                Accessible.name: step.modelData.title
                Accessible.checked: step.modelData.done
                Rectangle {
                    implicitWidth: 22
                    implicitHeight: 22
                    radius: 11
                    color: step.modelData.done ? Theme.success : "transparent"
                    border.width: step.modelData.done ? 0 : 2
                    border.color: Theme.borderStrong
                    Text {
                        anchors.centerIn: parent
                        visible: step.modelData.done
                        text: "✓"
                        color: Theme.textOnSuccess
                        font.pixelSize: Theme.fontSmall
                        font.weight: Font.Bold
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: step.modelData.title
                        color: step.modelData.done ? Theme.muted : Theme.text
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.Medium
                        font.strikeout: step.modelData.done
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: !step.modelData.done
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: step.modelData.detail
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                }
                AppButton {
                    visible: !step.modelData.done && step.modelData.action !== ""
                    kind: "secondary"
                    text: step.modelData.action
                    onClicked: {
                        if (step.modelData.go === "providers")
                            root.openProviders()
                        else if (step.modelData.go === "create")
                            root.createAgent()
                        else if (step.modelData.go === "store")
                            root.openStore()
                    }
                }
            }
        }
        AppButton {
            Layout.alignment: Qt.AlignRight
            visible: root.providerReady && root.hasAgent && root.talked
            kind: "primary"
            text: qsTr("Concluir")
            onClicked: App.setOnboarded(true)
        }
    }
}
