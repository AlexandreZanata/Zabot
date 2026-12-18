import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt.labs.folderlistmodel
import Zabot

// Arquivos da pasta de trabalho do agente (DEC-90). Clique numa pasta entra nela; clique num
// arquivo abre a pré-visualização aqui mesmo; duplo clique abre no programa padrão. O botão
// direito traz as outras ações. A lista acompanha sozinha o que o agente cria ou apaga.
Item {
    id: root
    property string title: ""
    property string botId: ""
    readonly property url home: Bots.workdir(botId)
    /// Arquivo em pré-visualização; vazio mostra a lista.
    property url selected: ""
    readonly property bool previewing: String(selected) !== ""

    onBotIdChanged: {
        selected = ""
        folder.folder = home
        search.text = ""
    }

    function sizeText(bytes) {
        if (bytes < 1024)
            return bytes + " B"
        if (bytes < 1048576)
            return Math.round(bytes / 1024) + " KB"
        return (bytes / 1048576).toFixed(1) + " MB"
    }

    function activate(url, isDir) {
        if (isDir) {
            folder.folder = url
            search.text = ""
        } else {
            root.selected = url
        }
    }

    // Caminho da pasta aberta a partir da pasta de trabalho, em pedaços clicáveis.
    readonly property var crumbs: {
        const relative = Actions.relativePath(root.home, folder.folder)
        const parts = relative === "." || relative === "" ? [] : relative.split("/")
        const list = [{ title: qsTr("Pasta de trabalho"), url: String(root.home) }]
        let url = String(root.home)
        for (const part of parts) {
            url = url + (url.endsWith("/") ? "" : "/") + encodeURIComponent(part)
            list.push({ title: part, url: url })
        }
        return list
    }

    FolderListModel {
        id: folder
        folder: root.home
        showDirsFirst: true
        showDotAndDotDot: false
        showHidden: hiddenButton.active
        sortCaseSensitive: false
        caseSensitive: false
        nameFilters: search.text.trim() === "" ? [] : ["*" + search.text.trim() + "*"]
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: root.previewing ? 1 : 0

        ColumnLayout {
            spacing: Theme.gap

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Layout.topMargin: Theme.pad
                spacing: 2
                IconButton {
                    iconName: "up"
                    tip: qsTr("Pasta acima")
                    enabled: String(folder.folder) !== String(root.home)
                    onClicked: folder.folder = folder.parentFolder
                }
                Flickable {
                    Layout.fillWidth: true
                    implicitHeight: 32
                    contentWidth: crumbRow.implicitWidth
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    flickableDirection: Flickable.HorizontalFlick
                    // O fim do caminho (a pasta aberta) fica sempre à vista.
                    onContentWidthChanged: contentX = Math.max(0, contentWidth - width)
                    Row {
                        id: crumbRow
                        height: parent.height
                        Repeater {
                            model: root.crumbs
                            Row {
                                id: crumb
                                required property var modelData
                                required property int index
                                height: crumbRow.height
                                Icon {
                                    visible: crumb.index > 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "chevron-right"
                                    size: 14
                                    color: Theme.faint
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    anchors.verticalCenter: parent.verticalCenter
                                    leftPadding: 4
                                    rightPadding: 4
                                    text: crumb.modelData.title
                                    color: crumb.index === root.crumbs.length - 1 ? Theme.text : crumbMouse.containsMouse ? Theme.secondary : Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                    MouseArea {
                                        id: crumbMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            folder.folder = crumb.modelData.url
                                            search.text = ""
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                IconButton {
                    id: hiddenButton
                    iconName: "eye-off"
                    tip: active ? "Esconder arquivos ocultos" : "Mostrar arquivos ocultos"
                    onClicked: active = !active
                }
                IconButton {
                    iconName: "external"
                    tip: qsTr("Abrir no gerenciador de arquivos")
                    onClicked: Actions.openFolder(Bots.workdirPath(root.botId))
                }
            }

            AppTextField {
                id: search
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                implicitHeight: 34
                font.pixelSize: Theme.fontBody
                placeholderText: qsTr("Filtrar nesta pasta")
                Keys.onEscapePressed: text = ""
            }

            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.leftMargin: Theme.pad - 4
                Layout.rightMargin: Theme.pad - 4
                clip: true
                model: folder
                spacing: 1
                ScrollIndicator.vertical: ScrollIndicator {}
                delegate: ItemDelegate {
                    id: row
                    required property string fileName
                    required property url fileUrl
                    required property bool fileIsDir
                    required property var fileSize
                    required property var fileModified
                    width: ListView.view.width
                    implicitHeight: 36
                    hoverEnabled: true
                    onClicked: root.activate(fileUrl, fileIsDir)
                    onDoubleClicked: if (!fileIsDir) Actions.openFile(fileUrl)
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: {
                            rowMenu.url = row.fileUrl
                            rowMenu.isDir = row.fileIsDir
                            rowMenu.popup()
                        }
                    }
                    background: Rectangle {
                        radius: Theme.radiusSmall
                        color: row.hovered ? Theme.raised : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: Theme.gap
                        Icon {
                            name: row.fileIsDir ? "folder" : "file"
                            size: 16
                            color: row.fileIsDir ? Theme.accent : Theme.muted
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: row.fileName
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideMiddle
                        }
                        Text {
                            textFormat: Text.PlainText
                            visible: !row.fileIsDir && list.width > 300
                            text: Qt.formatDateTime(row.fileModified, Qt.locale().dateTimeFormat(Locale.ShortFormat))
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                        Text {
                            textFormat: Text.PlainText
                            visible: !row.fileIsDir
                            Layout.preferredWidth: 56
                            horizontalAlignment: Text.AlignRight
                            text: root.sizeText(row.fileSize)
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                        Icon {
                            visible: row.fileIsDir
                            name: "chevron-right"
                            size: 14
                            color: Theme.faint
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                visible: folder.status === FolderListModel.Ready && folder.count === 0
                Layout.fillWidth: true
                Layout.bottomMargin: Theme.pad
                horizontalAlignment: Text.AlignHCenter
                text: search.text.trim() !== "" ? "Nada com esse nome nesta pasta." : "A pasta está vazia. O que o agente criar aparece aqui."
                color: Theme.faint
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSmall
            }
        }

        Loader {
            objectName: "filePreviewLoader"
            active: root.previewing
            sourceComponent: FilePreview {
                file: root.selected
                home: root.home
                onClosed: root.selected = ""
            }
        }
    }

    AppMenu {
        id: rowMenu
        property url url
        property bool isDir: false
        AppMenuItem {
            text: rowMenu.isDir ? "Entrar na pasta" : "Pré-visualizar"
            iconName: rowMenu.isDir ? "folder" : "file"
            onTriggered: root.activate(rowMenu.url, rowMenu.isDir)
        }
        AppMenuItem {
            text: qsTr("Abrir no programa padrão")
            iconName: "external"
            onTriggered: rowMenu.isDir ? Actions.openFolder(Actions.relativePath("", rowMenu.url)) : Actions.openFile(rowMenu.url)
        }
        AppMenuItem {
            text: qsTr("Mostrar na pasta")
            iconName: "folder"
            onTriggered: Actions.reveal(rowMenu.url)
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: qsTr("Copiar caminho")
            iconName: "copy"
            onTriggered: Actions.copy(Actions.relativePath("", rowMenu.url))
        }
        AppMenuItem {
            text: qsTr("Copiar caminho na pasta de trabalho")
            iconName: "copy"
            onTriggered: Actions.copy(Actions.relativePath(root.home, rowMenu.url))
        }
    }
}
