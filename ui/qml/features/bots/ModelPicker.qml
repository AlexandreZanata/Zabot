import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import Zabot
import "Labels.js" as Labels

// Seletor de agente (coluna da esquerda), modelo (lista com busca) e esforço (rodapé). A coluna só
// troca o agente em vista (`shown`); o bot muda quando o dono escolhe um modelo ou um esforço.
Popup {
    id: root
    property string agent: ""
    property string model: ""
    property string effort: ""
    signal picked(string agent, string model, string effort)

    property string shown: ""
    readonly property bool same: shown === agent

    property int rev: 0
    readonly property var options: {
        rev
        return Bots.agentOptions(shown)
    }
    readonly property var info: {
        const list = Bots.agents
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === shown)
                return list[i]
        }
        return ({ id: shown, name: shown, installed: false, trusted: false })
    }
    readonly property string currentModel: !same ? "" : model !== "" ? model : options.model
    readonly property string currentEffort: same && effort !== "" ? effort : options.effort

    // Um agente confiável e instalado, ainda sem opções lidas: lê agora.
    function readIfNeeded() {
        if (info.installed && info.trusted && !options.known && !options.probing)
            Bots.probe(shown)
    }
    readonly property var shownModels: {
        const needle = search.text.trim().toLowerCase()
        // Modelos escondidos nas configurações saem, menos o que o bot já usa.
        const all = options.models.filter(m => !m.hidden || m.id === currentModel)
        if (needle === "")
            return all
        return all.filter(m => m.name.toLowerCase().indexOf(needle) >= 0)
    }

    Connections {
        target: Bots
        function onAgentOptionsChanged() {
            root.rev++
        }
    }

    // Abre acima do botão (formulário) ou abaixo (barra do topo), no espaço que houver na janela.
    property bool above: false
    property real space: 640
    onAboutToShow: {
        shown = agent
        const top = parent.mapToItem(null, 0, 0).y
        space = above ? top - 20 : parent.Window.height - top - parent.height - 28
    }

    width: 452
    height: Math.max(240, Math.min(640, space))
    y: above ? -height - 8 : parent.height + 8
    padding: 0
    modal: false
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    onOpened: {
        search.text = ""
        readIfNeeded()
    }

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Theme.quick
        }
    }
    exit: Transition {
        NumberAnimation {
            property: "opacity"
            from: 1
            to: 0
            duration: Theme.still ? 0 : 90
        }
    }

    background: Rectangle {
        radius: Theme.radiusBubble
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }

    contentItem: RowLayout {
        spacing: 0

        // Agentes instalados.
        ColumnLayout {
            Layout.fillHeight: true
            Layout.preferredWidth: 64
            Layout.topMargin: 10
            spacing: 6
            Repeater {
                // Só os instalados e ligados (DEC-235); o "+" leva aos outros.
                model: Bots.agents.filter(a => (a.enabled && a.installed) || a.id === root.agent)
                AbstractButton {
                    id: tile
                    required property var modelData
                    readonly property bool chosen: modelData.id === root.shown
                    Layout.alignment: Qt.AlignHCenter
                    implicitWidth: 44
                    implicitHeight: 44
                    hoverEnabled: true
                    opacity: modelData.installed ? 1 : 0.45
                    onClicked: {
                        root.shown = modelData.id
                        search.text = ""
                        root.readIfNeeded()
                    }
                    ToolTip.visible: hovered
                    ToolTip.delay: 400
                    ToolTip.text: modelData.name + (modelData.installed ? "" : " (não encontrado neste computador)")
                    background: Rectangle {
                        radius: Theme.radius
                        color: tile.chosen ? Theme.hover : tile.hovered ? Theme.raised : "transparent"
                        border.width: tile.chosen ? 1 : 0
                        border.color: Theme.borderStrong
                    }
                    contentItem: Item {
                        ProviderLogo {
                            anchors.centerIn: parent
                            agent: tile.modelData.id
                            size: 22
                            fallbackColor: tile.chosen ? Theme.text : Theme.muted
                        }
                    }
                }
            }
            // DEC-235: "Adicionar provedor" abre a tela de provedores.
            AbstractButton {
                id: addProvider
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 44
                implicitHeight: 44
                hoverEnabled: true
                Accessible.name: qsTr("Adicionar provedor")
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("Adicionar provedor")
                onClicked: {
                    root.close()
                    Ui.navigate("settings", "providers")
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: addProvider.hovered ? Theme.raised : "transparent"
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: "plus"
                        size: 18
                        color: addProvider.hovered ? Theme.text : Theme.muted
                    }
                }
            }
            Item {
                Layout.fillHeight: true
            }
        }
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: Theme.border
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 12
                Layout.leftMargin: 20
                Layout.bottomMargin: 6
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    text: root.info.name
                    color: Theme.text
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: !root.info.installed ? (Bots.agentsLoading ? qsTr("Procurando no computador…") : qsTr("Não encontrado neste computador"))
                                               : !root.info.trusted ? "Ainda não é de confiança"
                                               : root.options.known ? root.options.models.length + " modelos"
                                               : "Agente instalado"
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                    elide: Text.ElideRight
                }
            }

            AppTextField {
                id: search
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                visible: root.options.models.length > 6
                placeholderText: qsTr("Buscar modelos")
                background: Rectangle {
                    radius: Theme.radius
                    color: Theme.surface
                }
            }

            // Modelos, ou o motivo de não haver lista.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ListView {
                    id: list
                    anchors.fill: parent
                    anchors.topMargin: 6
                    visible: root.options.models.length > 0
                    clip: true
                    model: root.shownModels
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollIndicator.vertical: ScrollIndicator {}
                    delegate: AbstractButton {
                        id: row
                        required property var modelData
                        readonly property bool chosen: modelData.id === root.currentModel
                        width: ListView.view.width
                        implicitHeight: 38
                        hoverEnabled: true
                        onClicked: root.picked(root.shown, modelData.id, root.same ? root.effort : "")
                        background: Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            radius: Theme.radius
                            color: row.hovered ? Theme.surface : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            Rectangle {
                                Layout.leftMargin: 20
                                width: 20
                                height: 20
                                radius: 10
                                color: row.chosen ? Theme.primary : "transparent"
                                border.width: row.chosen ? 0 : 1.5
                                border.color: Theme.faint
                                Icon {
                                    anchors.centerIn: parent
                                    visible: row.chosen
                                    name: "check"
                                    size: 13
                                    color: Theme.primaryText
                                }
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: row.modelData.name
                                color: Theme.text
                                font.pixelSize: Theme.fontTitle
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                                Layout.maximumWidth: 230
                            }
                            Rectangle {
                                visible: row.modelData.id === root.options.model
                                radius: height / 2
                                color: Theme.hover
                                implicitWidth: tag.implicitWidth + 16
                                implicitHeight: 20
                                Text {
                                    textFormat: Text.PlainText
                                    id: tag
                                    anchors.centerIn: parent
                                    text: qsTr("padrão")
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                }
                            }
                            Item {
                                Layout.fillWidth: true
                            }
                        }
                    }
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width - 48
                    visible: root.options.models.length === 0
                    spacing: 12
                    TypingDots {
                        Layout.alignment: Qt.AlignHCenter
                        visible: root.options.probing
                        dot: 6
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                        text: !root.info.installed ? "O programa deste agente não foi encontrado neste computador."
                                                   : !root.info.trusted ? "O zabot vai executar o " + root.info.name + " neste computador. Confirme que você confia nele para ver os modelos."
                                                   : root.options.probing ? "Lendo os modelos do agente. Na primeira vez leva alguns segundos."
                                                   : root.options.known ? "Este agente não oferece escolha de modelo."
                                                   : "Os modelos deste agente ainda não foram lidos."
                    }
                    // Instalar pelo instalador oficial (DEC-114), por clique do dono.
                    AppButton {
                        id: installButton
                        property int rev: 0
                        readonly property var setup: {
                            rev
                            return Setup.status(root.shown)
                        }
                        Layout.alignment: Qt.AlignHCenter
                        visible: !root.info.installed && Setup.available
                        kind: "accent"
                        iconName: "upload"
                        enabled: !setup.installing
                        text: setup.installing ? "Instalando…" : "Instalar"
                        onClicked: Setup.install(root.shown)
                        Connections {
                            target: Setup
                            function onStatusChanged(agent) {
                                if (agent === root.shown)
                                    installButton.rev++
                            }
                        }
                    }
                    AppButton {
                        Layout.alignment: Qt.AlignHCenter
                        visible: root.info.installed && !root.options.probing && (!root.info.trusted || !root.options.known)
                        kind: "primary"
                        text: !root.info.trusted ? "Confiar neste agente" : "Ler modelos"
                        onClicked: !root.info.trusted ? Bots.trust(root.shown) : Bots.probe(root.shown)
                    }
                    AppButton {
                        Layout.alignment: Qt.AlignHCenter
                        visible: !root.same && root.info.installed && root.info.trusted && root.options.known
                        kind: "primary"
                        text: qsTr("Usar este agente")
                        onClicked: root.picked(root.shown, "", "")
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.border
                visible: root.options.efforts.length > 0
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.margins: 8
                Layout.leftMargin: 20
                visible: root.options.efforts.length > 0
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Esforço")
                    color: Theme.muted
                    font.pixelSize: Theme.fontTitle
                }
                AbstractButton {
                    id: effortButton
                    implicitWidth: 160
                    implicitHeight: 40
                    hoverEnabled: true
                    onClicked: effortMenu.popup(effortButton, 0, -effortMenu.height - 6)
                    background: Rectangle {
                        radius: Theme.radius
                        color: effortButton.hovered ? Theme.hover : Theme.surface
                    }
                    contentItem: RowLayout {
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.leftMargin: 14
                            text: Labels.effort(root.currentEffort, Labels.nameOf(root.options.efforts, root.currentEffort))
                            color: Theme.text
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.Medium
                        }
                        Icon {
                            Layout.rightMargin: 10
                            name: "chevrons"
                            size: 16
                            color: Theme.muted
                        }
                    }
                    AppMenu {
                        id: effortMenu
                        implicitWidth: 180
                        Instantiator {
                            model: root.options.efforts
                            delegate: AppMenuItem {
                                required property var modelData
                                text: Labels.effort(modelData.id, modelData.name)
                                chosen: modelData.id === root.currentEffort
                                onTriggered: root.picked(root.shown, root.same ? root.model : "", modelData.id)
                            }
                            onObjectAdded: (index, object) => effortMenu.insertItem(index, object)
                            onObjectRemoved: (index, object) => effortMenu.removeItem(object)
                        }
                    }
                }
            }
        }
    }
}
