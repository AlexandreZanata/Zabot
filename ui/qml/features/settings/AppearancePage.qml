import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Aparência e idioma (auditoria de 2026-12-04, seção 8 itens 24 a 27; DEC-163, DEC-164 e
// DEC-210): tema (embutido ou de arquivo), contraste, tamanho do texto, movimento e idioma. Tudo
// vale na hora e fica gravado.
Flickable {
    id: root
    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    // Um grupo de escolha única: título, explicação e as opções em pílula.
    component Choice: ColumnLayout {
        id: choice
        property string heading
        property string detail
        property var options: []
        property string current
        signal picked(string key)
        Layout.fillWidth: true
        spacing: 6
        SectionLabel {
            Layout.topMargin: Theme.pad
            text: choice.heading
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: choice.detail
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontBody
        }
        SegmentedTabs {
            tabs: choice.options
            current: choice.current
            onPicked: key => choice.picked(key)
        }
    }

    // Uma linha da lista de temas: amostras, nome, "em uso" e os avisos.
    component ThemeRow: Rectangle {
        id: themeRow
        property string themeId
        property string title
        property string detail
        property bool usable: true
        property var swatches: []
        property var warnings: []
        readonly property bool chosen: App.theme === themeId
        implicitHeight: rowColumn.implicitHeight + 2 * Theme.pad
        radius: Theme.radius
        color: chosen ? Theme.surface : rowMouse.containsMouse && usable ? Theme.hover : "transparent"
        border.width: 1
        border.color: chosen ? Theme.borderStrong : Theme.border
        Accessible.role: Accessible.RadioButton
        Accessible.name: title
        Accessible.checked: chosen

        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: themeRow.usable
            cursorShape: themeRow.usable ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: App.theme = themeRow.themeId
        }
        ColumnLayout {
            id: rowColumn
            x: Theme.pad
            y: Theme.pad
            width: parent.width - 2 * Theme.pad
            spacing: 4
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                Row {
                    spacing: -6
                    visible: themeRow.swatches.length > 0
                    Repeater {
                        model: themeRow.swatches
                        Rectangle {
                            required property string modelData
                            width: 18
                            height: 18
                            radius: 9
                            color: modelData === "" ? "transparent" : modelData
                            border.width: 1
                            border.color: Theme.borderStrong
                        }
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: themeRow.title
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: themeRow.usable ? Theme.text : Theme.muted
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.Medium
                }
                Text {
                    text: themeRow.chosen ? qsTr("Em uso") : !themeRow.usable ? qsTr("Não carregou") : themeRow.detail
                    textFormat: Text.PlainText
                    color: themeRow.chosen ? Theme.accent : !themeRow.usable ? Theme.danger : Theme.muted
                    font.pixelSize: Theme.fontSmall
                }
            }
            Repeater {
                // Até cinco avisos; o resto vira uma contagem.
                model: themeRow.warnings.slice(0, 5)
                Text {
                    required property string modelData
                    Layout.fillWidth: true
                    text: "• " + modelData
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: themeRow.usable ? Theme.warning : Theme.danger
                    font.pixelSize: Theme.fontSmall
                }
            }
            Text {
                Layout.fillWidth: true
                visible: themeRow.warnings.length > 5
                text: qsTr("e mais %1 avisos").arg(themeRow.warnings.length - 5)
                textFormat: Text.PlainText
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    ColumnLayout {
        id: column
        x: Math.max(32, (root.width - width) / 2)
        y: 32
        width: Math.min(820, root.width - 64)
        spacing: Theme.pad

        PageHeader {
            Layout.fillWidth: true
            heading: qsTr("Aparência")
            subtitle: qsTr("Tema, contraste, tamanho do texto, movimento e idioma. Vale na hora.")
        }

        // Temas (DEC-210): "Do sistema" e cada tema da lista, embutido ou da pasta do dono. Um
        // arquivo com problema aparece com o motivo e não pode ser escolhido; os avisos de um tema
        // que carregou (chave desconhecida, cor inválida, contraste baixo) ficam embaixo dele.
        SectionLabel {
            Layout.topMargin: Theme.pad
            text: qsTr("Tema")
        }
        Text {
            Layout.fillWidth: true
            text: qsTr("Um tema é um arquivo JSON na pasta de temas: herda do escuro ou do claro e troca só as cores que quiser. Salvar o arquivo aplica na hora.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontBody
        }
        ThemeRow {
            Layout.fillWidth: true
            themeId: "system"
            title: qsTr("Do sistema")
            detail: qsTr("Escuro ou claro, como o sistema estiver")
            usable: true
            swatches: []
            warnings: []
        }
        Repeater {
            model: App.themes
            ThemeRow {
                required property var modelData
                Layout.fillWidth: true
                themeId: modelData.id
                title: modelData.builtin ? (modelData.id === "light" ? qsTr("Claro") : qsTr("Escuro")) : modelData.name
                detail: modelData.builtin ? qsTr("Embutido") : (modelData.light ? qsTr("Arquivo, sobre o claro") : qsTr("Arquivo, sobre o escuro"))
                usable: modelData.usable
                swatches: modelData.swatches
                warnings: modelData.warnings
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            AppButton {
                text: qsTr("Abrir a pasta")
                onClicked: App.openThemesFolder()
            }
            AppButton {
                kind: "ghost"
                text: qsTr("Recarregar")
                onClicked: App.reloadThemes()
            }
            Text {
                Layout.fillWidth: true
                text: App.themesDir
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }
        }
        Choice {
            heading: qsTr("Contraste")
            detail: qsTr("O alto deixa textos secundários e bordas mais fortes.")
            options: [
                { key: "normal", title: qsTr("Normal") },
                { key: "high", title: qsTr("Alto") }
            ]
            current: App.contrast
            onPicked: key => App.contrast = key
        }
        Choice {
            heading: qsTr("Tamanho do texto")
            options: [
                { key: "0.9", title: qsTr("Menor") },
                { key: "1", title: qsTr("Padrão") },
                { key: "1.15", title: qsTr("Maior") },
                { key: "1.3", title: qsTr("Grande") },
                { key: "1.5", title: qsTr("Muito grande") }
            ]
            current: {
                // A escolha mais próxima da escala gravada.
                let best = "1"
                let gap = 10
                for (const o of ["0.9", "1", "1.15", "1.3", "1.5"]) {
                    const d = Math.abs(Number(o) - App.textScale)
                    if (d < gap) {
                        gap = d
                        best = o
                    }
                }
                return best
            }
            onPicked: key => App.textScale = Number(key)
        }
        Choice {
            heading: qsTr("Movimento")
            detail: qsTr("Reduzido para as animações decorativas e deixa as transições instantâneas.")
            options: [
                { key: "system", title: qsTr("Do sistema") },
                { key: "reduced", title: qsTr("Reduzido") },
                { key: "full", title: qsTr("Completo") }
            ]
            current: App.motion
            onPicked: key => App.motion = key
        }
        Choice {
            heading: qsTr("Idioma")
            detail: qsTr("Textos do zabot. As respostas dos agentes seguem a língua da conversa.")
            options: App.languages.map(code => ({
                key: code,
                title: code === "system" ? qsTr("Do sistema") : code === "pt_BR" ? "Português (Brasil)" : code === "en" ? "English" : code
            }))
            current: App.language
            onPicked: key => App.language = key
        }
    }
}
