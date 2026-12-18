import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Pdf
import Zabot

// PDF na pré-visualização de arquivos (DEC-90). Só é carregado quando o arquivo é PDF e o app
// foi montado com o Qt PDF; abrir outro arquivo destrói o documento.
Item {
    id: root
    property url file

    PdfDocument {
        id: pdf
        source: root.file
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.gap
            spacing: 2
            visible: pdf.status === PdfDocument.Ready
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 6
                text: "Página " + (view.currentPage + 1) + " de " + pdf.pageCount
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
            Item {
                Layout.fillWidth: true
            }
            IconButton {
                iconName: "minus"
                tip: qsTr("Diminuir")
                onClicked: view.renderScale = Math.max(0.25, view.renderScale / 1.25)
            }
            Text {
                textFormat: Text.PlainText
                text: Math.round(view.renderScale * 100) + "%"
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
            IconButton {
                iconName: "plus"
                tip: qsTr("Aumentar")
                onClicked: view.renderScale = Math.min(6, view.renderScale * 1.25)
            }
            IconButton {
                iconName: "chevrons"
                tip: qsTr("Caber na largura")
                onClicked: view.scaleToWidth(view.width, view.height)
            }
            IconButton {
                iconName: "copy"
                tip: qsTr("Copiar o texto selecionado")
                onClicked: view.copySelectionToClipboard()
            }
        }

        PdfMultiPageView {
            id: view
            Layout.fillWidth: true
            Layout.fillHeight: true
            document: pdf
            visible: pdf.status === PdfDocument.Ready
            // Abre já na largura do painel, que é estreito.
            Component.onCompleted: fit.start()
            Timer {
                id: fit
                interval: 0
                onTriggered: if (pdf.status === PdfDocument.Ready && view.width > 0) view.scaleToWidth(view.width, view.height)
            }
            Connections {
                target: pdf
                function onStatusChanged() {
                    if (pdf.status === PdfDocument.Ready)
                        fit.start()
                }
            }
        }

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: pdf.status === PdfDocument.Error
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            text: "Não deu para abrir este PDF (" + pdf.error + ")."
            color: Theme.muted
            font.pixelSize: Theme.fontBody
        }
        BusyIndicator {
            Layout.alignment: Qt.AlignCenter
            visible: pdf.status === PdfDocument.Loading
            running: visible
        }
    }
}
