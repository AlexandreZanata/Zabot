import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Pré-visualização de um arquivo da pasta de trabalho (DEC-90): texto e código com realce,
// Markdown formatado (o mesmo do chat), imagens e PDF. O resto abre no programa padrão.
Item {
    id: root
    property url file
    property url home
    signal closed()

    property var info: ({})
    readonly property string kind: info.kind || "missing"
    // Realce de sintaxe em arquivo grande deixaria a tela lenta; acima disso, texto puro.
    readonly property int highlightLimit: 200 * 1024
    // `Formatado` ou `Código`, para Markdown.
    property string markdownMode: "formatted"
    property bool fitImage: true

    // A leitura roda fora da janela (DEC-84); só vale a resposta do último pedido.
    property int ticket: 0
    function reload() {
        ticket += 1
        Actions.loadPreview(root.file, ticket)
    }
    Connections {
        target: Actions
        function onPreviewLoaded(number, data) {
            if (number === root.ticket)
                root.info = data
        }
    }
    onFileChanged: reload()
    Component.onCompleted: reload()
    Keys.onEscapePressed: root.closed()
    focus: true

    function sizeText(bytes) {
        if (bytes === undefined)
            return ""
        if (bytes < 1024)
            return bytes + " B"
        if (bytes < 1048576)
            return Math.round(bytes / 1024) + " KB"
        return (bytes / 1048576).toFixed(1) + " MB"
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.pad
            Layout.bottomMargin: Theme.gap
            spacing: 2
            IconButton {
                iconName: "back"
                tip: qsTr("Voltar à lista")
                onClicked: root.closed()
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 4
                spacing: 0
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.info.name || ""
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.Medium
                    elide: Text.ElideMiddle
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: root.kind !== "missing"
                    text: root.sizeText(root.info.size) + (root.info.modified ? " · " + root.info.modified : "")
                        + (copied.running ? " · caminho copiado" : "")
                    color: copied.running ? Theme.success : Theme.faint
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideRight
                }
            }
            IconButton {
                iconName: "refresh"
                tip: qsTr("Recarregar")
                onClicked: root.reload()
            }
            IconButton {
                iconName: "copy"
                tip: qsTr("Copiar o caminho na pasta de trabalho")
                enabled: root.kind !== "missing"
                onClicked: {
                    Actions.copy(Actions.relativePath(root.home, root.file))
                    copied.restart()
                }
            }
            IconButton {
                iconName: "folder"
                tip: qsTr("Mostrar na pasta")
                enabled: root.kind !== "missing"
                onClicked: Actions.reveal(root.file)
            }
            IconButton {
                iconName: "external"
                tip: qsTr("Abrir no programa padrão")
                enabled: root.kind !== "missing"
                onClicked: Actions.openFile(root.file)
            }
        }
        Timer {
            id: copied
            interval: 1800
        }

        // Markdown: formatado ou o código, e o aviso de arquivo cortado.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.pad
            Layout.rightMargin: Theme.pad
            Layout.bottomMargin: Theme.gap
            visible: root.kind === "markdown" || root.info.truncated === true
            SegmentedTabs {
                visible: root.kind === "markdown"
                tabs: [{ key: "formatted", title: qsTr("Formatado") }, { key: "source", title: qsTr("Código") }]
                current: root.markdownMode
                onPicked: key => root.markdownMode = key
            }
            Item {
                Layout.fillWidth: true
            }
            Text {
                textFormat: Text.PlainText
                visible: root.info.truncated === true
                text: qsTr("Mostrando só o começo (512 KB)")
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: Theme.pad
            Layout.rightMargin: Theme.pad
            Layout.bottomMargin: Theme.pad
            radius: Theme.radius
            color: Theme.sheet
            border.width: 1
            border.color: Theme.border
            clip: true

            // Texto, código e Markdown em código.
            Flickable {
                id: textScroll
                anchors.fill: parent
                anchors.margins: 1
                visible: root.kind === "text" || (root.kind === "markdown" && root.markdownMode === "source")
                contentHeight: code.implicitHeight + 2 * Theme.pad
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                CodePane {
                    id: code
                    x: Theme.pad
                    y: Theme.pad
                    width: textScroll.width - 2 * Theme.pad
                    text: textScroll.visible ? (root.info.text || "") : ""
                    language: (root.info.text || "").length > root.highlightLimit ? "" : (root.kind === "markdown" ? "markdown" : (root.info.suffix || ""))
                    fontSize: Theme.fontSmall
                }
            }

            Flickable {
                id: markdownScroll
                anchors.fill: parent
                anchors.margins: 1
                visible: root.kind === "markdown" && root.markdownMode === "formatted"
                contentHeight: rendered.implicitHeight + 2 * Theme.padLarge
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                MarkdownView {
                    id: rendered
                    x: Theme.padLarge
                    y: Theme.padLarge
                    width: markdownScroll.width - 2 * Theme.padLarge
                    blocks: markdownScroll.visible ? (root.info.blocks || []) : []
                    fontSize: Theme.fontBody
                    baseDir: root.info.folder || ""
                    onLinkActivated: link => Actions.askOpen(link)
                }
            }

            // Imagem: cabe na área ou em tamanho real (clique alterna).
            Flickable {
                id: imageScroll
                anchors.fill: parent
                visible: root.kind === "image"
                contentWidth: Math.max(width, picture.width)
                contentHeight: Math.max(height, picture.height)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                ScrollBar.horizontal: ScrollBar {}
                Image {
                    id: picture
                    source: root.kind === "image" ? root.file : ""
                    asynchronous: true
                    cache: false
                    fillMode: Image.PreserveAspectFit
                    // Bitmap enorme não vira textura enorme (teto fixo: ligado ao tamanho implícito,
                    // que depende do próprio sourceSize, dava um binding loop).
                    sourceSize.width: 4096
                    sourceSize.height: 4096
                    width: root.fitImage ? Math.min(imageScroll.width - 2 * Theme.pad, implicitWidth) : implicitWidth
                    height: root.fitImage ? Math.min(imageScroll.height - 2 * Theme.pad, implicitHeight) : implicitHeight
                    x: Math.max(0, (imageScroll.contentWidth - width) / 2)
                    y: Math.max(0, (imageScroll.contentHeight - height) / 2)
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: root.fitImage ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: root.fitImage = !root.fitImage
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    visible: picture.status === Image.Error
                    anchors.centerIn: parent
                    text: qsTr("Não deu para abrir esta imagem.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
            }
            Text {
                textFormat: Text.PlainText
                visible: root.kind === "image" && picture.status === Image.Ready
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.gap
                text: picture.implicitWidth + " × " + picture.implicitHeight + (root.fitImage ? "" : " · 100%")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }

            // PDF: só carrega o visualizador (e o Qt PDF) quando é PDF.
            Loader {
                anchors.fill: parent
                active: root.kind === "pdf" && App.pdfViewer
                source: "PdfPreview.qml"
                onLoaded: item.file = Qt.binding(() => root.file)
            }

            // O que não dá para mostrar aqui.
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.min(parent.width - 2 * Theme.padLarge, 320)
                visible: root.kind === "binary" || root.kind === "missing" || (root.kind === "pdf" && !App.pdfViewer)
                spacing: Theme.pad
                Icon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "file"
                    size: 32
                    color: Theme.faint
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: root.kind === "missing" ? "O arquivo não existe mais (ou não dá para ler)."
                        : "Este tipo de arquivo não tem pré-visualização aqui."
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
                AppButton {
                    Layout.alignment: Qt.AlignHCenter
                    visible: root.kind !== "missing"
                    text: qsTr("Abrir no programa padrão")
                    onClicked: Actions.openFile(root.file)
                }
            }
        }
    }
}
