import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Terminal interno (DEC-87): o shell do sistema na pasta de trabalho do bot, dentro do zabot. Cada
// bot tem as suas abas; elas continuam abertas ao trocar de painel ou de bot.
Item {
    id: root
    property string title: ""
    property string botId: ""
    readonly property string path: Bots.workdirPath(botId)
    property var consoles: []
    property string current: ""
    property string error: ""
    property bool opening: false
    readonly property var currentInfo: {
        for (const c of consoles) {
            if (c.id === current) {
                return c
            }
        }
        return null
    }

    function refresh() {
        consoles = Consoles.list(botId)
        if (!consoles.some(c => c.id === current)) {
            current = consoles.length > 0 ? consoles[consoles.length - 1].id : ""
        }
    }
    function openNew() {
        if (opening || !Consoles.available || botId === "") {
            return
        }
        opening = true
        error = ""
        Consoles.open(botId, path, view.columns, view.lines)
    }
    function ensureOne() {
        refresh()
        if (visible && consoles.length === 0 && error === "") {
            openNew()
        }
    }

    onBotIdChanged: {
        current = ""
        error = ""
        ensureOne()
    }
    onVisibleChanged: {
        if (visible) {
            ensureOne()
            view.forceActiveFocus()
        }
    }
    Component.onCompleted: Qt.callLater(ensureOne)

    Connections {
        target: Consoles
        function onListChanged() {
            root.refresh()
        }
        function onOpened(botId, id) {
            if (botId !== root.botId) {
                return
            }
            root.opening = false
            root.refresh()
            root.current = id
            view.forceActiveFocus()
        }
        function onFailed(botId, message) {
            if (botId !== root.botId) {
                return
            }
            root.opening = false
            root.error = message
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Abas dos consoles do bot.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gap
            Layout.rightMargin: Theme.gap
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            spacing: 4

            Flickable {
                Layout.fillWidth: true
                implicitHeight: 30
                contentWidth: tabs.implicitWidth
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                Row {
                    id: tabs
                    spacing: 4
                    Repeater {
                        model: root.consoles
                        delegate: Rectangle {
                            id: tab
                            required property var modelData
                            readonly property bool selected: modelData.id === root.current
                            width: Math.min(200, label.implicitWidth + closer.width + 24)
                            height: 30
                            radius: Theme.radiusSmall
                            color: selected ? Theme.raised : tabMouse.containsMouse ? Theme.hover : "transparent"
                            border.width: selected ? 1 : 0
                            border.color: Theme.border
                            MouseArea {
                                id: tabMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                                onClicked: mouse => {
                                    if (mouse.button === Qt.MiddleButton) {
                                        Consoles.close(tab.modelData.id)
                                    } else {
                                        root.current = tab.modelData.id
                                        view.forceActiveFocus()
                                    }
                                }
                            }
                            Text {
                                textFormat: Text.PlainText
                                id: label
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                anchors.right: closer.left
                                anchors.verticalCenter: parent.verticalCenter
                                text: tab.modelData.title + (tab.modelData.exited ? " (saiu)" : "")
                                color: tab.selected ? Theme.text : Theme.muted
                                font.pixelSize: Theme.fontSmall
                                elide: Text.ElideRight
                            }
                            IconButton {
                                id: closer
                                anchors.right: parent.right
                                anchors.rightMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                implicitWidth: 24
                                implicitHeight: 24
                                iconSize: 14
                                iconName: "close"
                                tip: qsTr("Fechar (encerra o shell)")
                                onClicked: Consoles.close(tab.modelData.id)
                            }
                        }
                    }
                }
            }
            IconButton {
                iconName: "plus"
                tip: qsTr("Novo terminal")
                enabled: Consoles.available && !root.opening
                onClicked: root.openNew()
            }
            IconButton {
                iconName: "copy"
                tip: qsTr("Copiar seleção (Ctrl+Shift+C)")
                enabled: view.hasSelection
                onClicked: view.copy()
            }
            IconButton {
                iconName: "external"
                tip: qsTr("Abrir o terminal do sistema nesta pasta")
                onClicked: Actions.openTerminal(root.path)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.terminalBg

            TerminalView {
                id: view
                anchors.fill: parent
                anchors.margins: 6
                source: Consoles
                consoleId: root.current
                focus: true
                foreground: Theme.terminalText
                background: Theme.terminalBg
                selectionColor: Theme.terminalSelection
                fontSize: 10
                onBell: bellFlash.restart()
            }

            // Campainha: um lampejo discreto na borda.
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: 2
                border.color: Theme.warning
                opacity: 0
                SequentialAnimation on opacity {
                    id: bellFlash
                    running: false
                    NumberAnimation {
                        to: 0.8
                        duration: 60
                    }
                    NumberAnimation {
                        to: 0
                        duration: 300
                    }
                }
            }

            // Voltar ao fim quando rolado para o histórico.
            IconButton {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.gap
                visible: view.scrolled > 0
                iconName: "chevron-down"
                tip: qsTr("Ir para o fim")
                onClicked: view.scrollToBottom()
            }

            // Sem console: abrindo, erro ou terminal indisponível.
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 2 * Theme.padLarge, 420)
                visible: root.current === ""
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    color: root.error !== "" ? Theme.danger : Theme.muted
                    font.pixelSize: Theme.fontSmall
                    text: !Consoles.available ? "O terminal interno não está disponível neste processo."
                        : root.error !== "" ? "O terminal não abriu: " + root.error
                        : root.opening ? "Abrindo o terminal…" : "Nenhum terminal aberto."
                }
                AppButton {
                    Layout.alignment: Qt.AlignHCenter
                    visible: Consoles.available && !root.opening
                    text: qsTr("Abrir terminal")
                    iconName: "terminal"
                    kind: "primary"
                    onClicked: root.openNew()
                }
            }

            // O shell saiu: a tela fica para leitura, com opção de abrir outro.
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                implicitHeight: exitRow.implicitHeight + 2 * Theme.gap
                visible: root.currentInfo !== null && root.currentInfo.exited
                color: Theme.surface
                RowLayout {
                    id: exitRow
                    anchors.fill: parent
                    anchors.margins: Theme.gap
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: root.currentInfo ? "O shell saiu (código " + root.currentInfo.exitCode + ")." : ""
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                    AppButton {
                        text: qsTr("Novo terminal")
                        kind: "ghost"
                        onClicked: {
                            Consoles.close(root.current)
                            root.openNew()
                        }
                    }
                }
            }
        }
    }
}
