import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// The single memory of the project (ADR-0024): search, read and delete pages.
Item {
    id: root
    property string projectId
    property var pages: []
    property string open: ""
    property string body: ""
    property string error: ""
    property bool installing: false
    readonly property bool installed: Dev.memory.installed === true

    function reload() {
        if (!visible || projectId === "" || !installed)
            return
        const words = search.text.trim()
        const use = (ok, r, why) => {
            if (words !== search.text.trim())
                return
            root.error = ok ? "" : why
            root.pages = ok ? (r.hits || r.pages || []) : []
        }
        if (words === "")
            Dev.call(root, "memory/recent", { project_id: projectId, limit: 40 }, use)
        else
            Dev.call(root, "memory/search", { project_id: projectId, query: words, limit: 20 }, use)
    }
    function read(path) {
        open = path
        body = ""
        Dev.call(root, "memory/read", { project_id: projectId, path: path }, (ok, r, why) => {
            if (path === root.open)
                root.body = ok ? r.body : why
        })
    }
    onVisibleChanged: reload()
    onProjectIdChanged: {
        open = ""
        pages = []
        reload()
    }
    onInstalledChanged: reload()
    Component.onCompleted: reload()
    Connections {
        target: Dev
        function onEvent(type, sessionId, payload) {
            if (type === "dev.memory_changed")
                root.reload()
        }
    }

    ConfirmDialog {
        id: removeDialog
        heading: qsTr("Apagar esta página da memória?")
        message: payload ? payload.path : ""
        confirmText: qsTr("Apagar")
        destructive: true
        onConfirmed: data => Dev.call(root, "memory/remove", { project_id: root.projectId, path: data.path }, (ok, r, why) => {
            if (ok)
                root.open = ""
            else
                Dev.failed(why)
        })
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - 48
        visible: !root.installed
        spacing: 12
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("A memória do projeto usa o programa ai-memory, que roda só neste computador. O Zabot baixa a versão %1 e confere o arquivo antes de usar.").arg(Dev.memory.version || "")
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }
        AppButton {
            Layout.alignment: Qt.AlignHCenter
            kind: "primary"
            enabled: !root.installing
            text: root.installing ? qsTr("Instalando") : qsTr("Instalar a memória")
            onClicked: {
                root.installing = true
                Dev.call(root, "memory/install", {}, (ok, r, why) => {
                    root.installing = false
                    if (!ok)
                        Dev.failed(why)
                })
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        visible: root.installed
        spacing: 0
        AppTextField {
            id: search
            Layout.fillWidth: true
            Layout.margins: 10
            visible: root.open === ""
            placeholderText: qsTr("Buscar na memória do projeto")
            onTextChanged: searchTimer.restart()
            Timer {
                id: searchTimer
                interval: 250
                onTriggered: root.reload()
            }
        }
        Text {
            Layout.fillWidth: true
            Layout.margins: 14
            visible: root.open === "" && root.pages.length === 0
            wrapMode: Text.Wrap
            text: root.error !== "" ? root.error : search.text !== "" ? qsTr("Nada encontrado.") : qsTr("Cada entrega deixa aqui uma página com o que foi feito e decidido.")
            color: root.error !== "" ? Theme.danger : Theme.muted
            font.pixelSize: Theme.fontSmall
            textFormat: Text.PlainText
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.open === ""
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.pages
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: page
                required property var modelData
                width: ListView.view.width
                hoverEnabled: true
                topPadding: 8
                bottomPadding: 8
                Accessible.name: modelData.title || modelData.path
                onClicked: root.read(modelData.path)
                background: Rectangle {
                    color: page.hovered ? Theme.hover : "transparent"
                }
                contentItem: Column {
                    leftPadding: 14
                    rightPadding: 14
                    spacing: 2
                    Text {
                        width: page.width - 28
                        textFormat: Text.PlainText
                        text: page.modelData.title || page.modelData.path
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        width: page.width - 28
                        textFormat: Text.PlainText
                        text: page.modelData.path
                        color: Theme.faint
                        font.pixelSize: Theme.fontTiny
                        elide: Text.ElideMiddle
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            visible: root.open !== ""
            IconButton {
                iconName: "back"
                tip: qsTr("Voltar à lista")
                onClicked: root.open = ""
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.open
                color: Theme.secondary
                font.pixelSize: Theme.fontCaption
                elide: Text.ElideMiddle
            }
            IconButton {
                iconName: "trash"
                tip: qsTr("Apagar esta página")
                onClicked: removeDialog.ask({ path: root.open })
            }
        }
        ScrollView {
            id: reader
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.open !== ""
            contentWidth: availableWidth
            clip: true
            MarkdownView {
                x: 14
                width: reader.availableWidth - 28
                blocks: root.open === "" ? [] : Markdown.blocks(root.body)
                fontSize: Theme.fontSmall
                onLinkActivated: link => Actions.askOpen(link)
            }
        }
    }
}
