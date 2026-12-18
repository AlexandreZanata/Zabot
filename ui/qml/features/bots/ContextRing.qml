import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Ocupação do contexto da sessão no campo de mensagem (DEC-171, DEC-174): um anel com o
// percentual; o clique abre o painel com a divisão estimada por origem, a compactação e o
// "Novo chat". Sem janela informada pelo agente, o anel fica vazio e o painel diz por quê.
AbstractButton {
    id: root
    /// 0 a 100; -1 se o agente não informou a janela.
    property int percent: -1
    property real used: 0
    property real size: 0
    /// `[{part, label, tokens}]`, a soma é `used`.
    property var breakdown: []
    /// Percentual da compactação automática; zero desligada.
    property int threshold: 0
    property int compactions: 0
    property bool stalled: false
    /// O agente está respondendo: compactar e começar um novo chat esperam.
    property bool busy: false
    signal compact
    signal thresholdChosen(int percent)
    signal newChat

    /// O agente informou a janela de contexto.
    readonly property bool known: percent >= 0 && size > 0
    implicitWidth: 36
    implicitHeight: 36
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: ToolTip.text
    ToolTip.visible: hovered && !panel.opened
    ToolTip.delay: 600
    ToolTip.text: root.known ? qsTr("Contexto: %1% usado").arg(root.percent) : qsTr("Contexto")
    onClicked: panel.opened ? panel.close() : panel.open()

    readonly property color tone: root.stalled || root.percent >= 95 ? Theme.danger
                                : root.threshold > 0 && root.percent >= root.threshold - 10 ? Theme.warning
                                : Theme.muted

    /// Cor de cada origem; a mesma no anel, na barra e na lista.
    function colorOf(part) {
        switch (part) {
        case "instructions": return "#4f8ff7"
        case "recap": return "#9b87f5"
        case "messages": return Theme.secondary
        case "tools": return "#e8763a"
        default: return Theme.faint
        }
    }

    /// "376", "9,9 mil", "400 mil", "1,2 mi".
    function tokens(value) {
        const locale = Qt.locale("pt_BR")
        function abbreviated(n) {
            const text = n >= 100 ? Math.round(n).toLocaleString(locale, "f", 0)
                                  : n.toLocaleString(locale, "f", 1)
            return text.replace(/,0$/, "")
        }
        if (value >= 1000000)
            return abbreviated(value / 1000000) + " mi"
        if (value >= 1000)
            return abbreviated(value / 1000) + " mil"
        return Math.round(value).toString()
    }

    background: Rectangle {
        radius: 18
        color: root.down || panel.opened || root.hovered ? Theme.hover : "transparent"
    }
    contentItem: Item {
        Canvas {
            id: ring
            anchors.centerIn: parent
            width: 20
            height: 20
            property real share: Math.max(0, Math.min(100, root.percent)) / 100
            property color track: Theme.hover
            property color fill: root.tone
            onShareChanged: requestPaint()
            onFillChanged: requestPaint()
            onTrackChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                const r = width / 2 - 2
                ctx.lineWidth = 2.5
                ctx.lineCap = "round"
                ctx.strokeStyle = Qt.lighter(track, 1.6)
                ctx.beginPath()
                ctx.arc(width / 2, height / 2, r, 0, Math.PI * 2)
                ctx.stroke()
                if (share > 0) {
                    ctx.strokeStyle = fill
                    ctx.beginPath()
                    ctx.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * share)
                    ctx.stroke()
                }
            }
        }
    }

    Popup {
        id: panel
        width: 340
        padding: 0
        x: Math.min(0, root.width - width)
        y: -implicitHeight - 8
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        background: Rectangle {
            radius: 12
            color: Theme.raised
            border.color: Theme.border
        }

        contentItem: ColumnLayout {
            spacing: 0

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 18
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Contexto")
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                    }
                    Text {
                        visible: root.known
                        textFormat: Text.PlainText
                        text: qsTr("%1% usado").arg(Math.max(0, root.percent))
                        color: root.tone === Theme.muted ? Theme.secondary : root.tone
                        font.pixelSize: Theme.fontTitle
                    }
                }

                // Barra segmentada: uma fatia por origem, o resto é espaço livre.
                Text {
                    visible: !root.known
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("O agente ainda não informou o uso do contexto desta conversa.")
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }

                Item {
                    id: bar
                    visible: root.known
                    Layout.fillWidth: true
                    Layout.preferredHeight: 8
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: qsTr("Contexto usado: %1%").arg(Math.max(0, root.percent))
                    Rectangle {
                        anchors.fill: parent
                        radius: 4
                        color: Theme.hover
                    }
                    Row {
                        height: parent.height
                        spacing: 3
                        Repeater {
                            model: root.breakdown
                            delegate: Rectangle {
                                required property var modelData
                                height: bar.height
                                width: root.size > 0
                                       ? Math.max(4, bar.width * modelData.tokens / root.size - 3) : 0
                                radius: 4
                                color: root.colorOf(modelData.part)
                            }
                        }
                    }
                }

                Text {
                    visible: root.known
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: qsTr("Estimativa: %1 de %2 tokens").arg(root.tokens(root.used)).arg(root.tokens(root.size))
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }

                ColumnLayout {
                    visible: root.known
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8
                    Repeater {
                        model: root.breakdown
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 10
                            Rectangle {
                                Layout.preferredWidth: 10
                                Layout.preferredHeight: 10
                                radius: 5
                                color: root.colorOf(modelData.part)
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: modelData.label
                                color: Theme.text
                                font.pixelSize: Theme.fontBody
                                elide: Text.ElideRight
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: root.tokens(modelData.tokens)
                                color: Theme.text
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Rectangle {
                            Layout.preferredWidth: 10
                            Layout.preferredHeight: 10
                            radius: 5
                            color: Theme.hover
                            border.color: Theme.border
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: qsTr("Espaço livre")
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: root.tokens(Math.max(0, root.size - root.used))
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                        }
                    }
                }

                // Compactação: o que vale agora, "Compactar agora" e o limiar.
                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 6
                    spacing: 6
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: (root.stalled ? qsTr("A compactação automática parou: não liberava espaço.")
                               : root.threshold > 0 ? qsTr("O zabot compacta sozinho em %1%.").arg(root.threshold)
                               : qsTr("Compactação automática desligada."))
                              + (root.compactions > 0 ? " " + qsTr("%n compactação(ões) nesta conversa.", "", root.compactions) : "")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    IconButton {
                        implicitWidth: 28
                        implicitHeight: 28
                        iconSize: 15
                        iconName: "layers"
                        enabled: !root.busy
                        tip: root.busy ? qsTr("Espere o agente terminar para compactar") : qsTr("Compactar agora")
                        onClicked: {
                            panel.close()
                            root.compact()
                        }
                    }
                    IconButton {
                        id: limitButton
                        implicitWidth: 28
                        implicitHeight: 28
                        iconSize: 15
                        iconName: "gauge"
                        tip: qsTr("Quando compactar sozinho")
                        onClicked: limits.popup(limitButton, 0, limitButton.height)
                    }
                    AppMenu {
                        id: limits
                        AppMenuItem {
                            text: qsTr("Compactar sozinho em 75%")
                            chosen: root.threshold === 75
                            onTriggered: root.thresholdChosen(75)
                        }
                        AppMenuItem {
                            text: qsTr("Compactar sozinho em 85%")
                            chosen: root.threshold === 85
                            onTriggered: root.thresholdChosen(85)
                        }
                        AppMenuItem {
                            text: qsTr("Compactar sozinho em 95%")
                            chosen: root.threshold === 95
                            onTriggered: root.thresholdChosen(95)
                        }
                        AppMenuItem {
                            text: qsTr("Não compactar sozinho")
                            chosen: root.threshold === 0
                            onTriggered: root.thresholdChosen(0)
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: Theme.border
            }

            // "Novo chat": a próxima mensagem abre uma sessão nova só com as instruções do bot.
            AbstractButton {
                id: fresh
                Layout.fillWidth: true
                Layout.preferredHeight: 52
                hoverEnabled: true
                enabled: !root.busy
                Accessible.name: qsTr("Novo chat")
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: root.busy ? qsTr("Espere o agente terminar")
                                        : qsTr("Limpa o contexto do agente: a próxima mensagem começa uma sessão nova só com as instruções do bot. O histórico continua aqui.")
                onClicked: {
                    panel.close()
                    root.newChat()
                }
                background: Rectangle {
                    color: fresh.hovered ? Theme.hover : "transparent"
                    radius: 12
                    // Só os cantos de baixo ficam redondos.
                    Rectangle {
                        anchors.top: parent.top
                        width: parent.width
                        height: parent.radius
                        color: parent.color
                    }
                }
                contentItem: RowLayout {
                    spacing: 10
                    Item {
                        Layout.preferredWidth: 8
                    }
                    Icon {
                        name: "message-plus"
                        size: 18
                        color: fresh.enabled ? Theme.text : Theme.faint
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Novo chat")
                        color: fresh.enabled ? Theme.text : Theme.faint
                        font.pixelSize: Theme.fontTitle
                    }
                }
            }
        }
    }
}
