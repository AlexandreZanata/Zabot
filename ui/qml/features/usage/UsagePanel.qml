import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "UsageText.js" as UsageText

// Painel "Uso · todos os agentes" (DEC-228), aberto pela faixa de uso. Uma linha por provedor
// conectado; a seta abre ao lado o painel do provedor, com as janelas da conta ativa e as contas.
// Não há "Detalhes e histórico de uso": o zabot não guarda histórico do uso (só a leitura mais
// recente fica na memória), então o rodapé leva só a "Gerenciar Contas…".
Popup {
    id: root
    signal manageAccounts

    /// "detailed" ou "compact", lembrado entre as aberturas.
    property string mode: Ui.value("usage.mode", "detailed")
    /// O provedor aberto ao lado; vazio fecha o painel lateral.
    property string detailAgent: ""
    readonly property var providers: Usage.providers
    readonly property int mainWidth: 360

    onModeChanged: Ui.setValue("usage.mode", mode)
    onClosed: detailAgent = ""

    padding: 0
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
    implicitWidth: row.implicitWidth
    implicitHeight: row.implicitHeight
    background: null

    enter: Transition {
        NumberAnimation {
            property: "opacity"
            from: 0
            to: 1
            duration: Theme.quick
        }
    }

    contentItem: Row {
        id: row
        spacing: 8

        // --- Todos os provedores ------------------------------------------------------------
        Rectangle {
            id: mainCard
            width: root.mainWidth
            height: Math.max(mainColumn.implicitHeight + 2 * Theme.pad, side.visible ? side.height : 0)
            radius: Theme.radiusLarge
            color: Theme.bg
            border.width: 1
            border.color: Theme.borderStrong

            ColumnLayout {
                id: mainColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.pad
                spacing: Theme.gap

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: qsTr("Uso · todos os agentes")
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    AbstractButton {
                        id: sortButton
                        implicitHeight: 28
                        leftPadding: 10
                        rightPadding: 8
                        hoverEnabled: true
                        Accessible.name: qsTr("Ordenar por %1").arg(text)
                        text: Usage.sort === "name" ? qsTr("Nome") : qsTr("Usado")
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: Usage.sort === "name" ? qsTr("Em ordem de nome; clique para o mais usado primeiro")
                                                            : qsTr("Mais usado primeiro; clique para ordem de nome")
                        onClicked: Usage.sort = Usage.sort === "name" ? "used" : "name"
                        background: Rectangle {
                            radius: height / 2
                            color: sortButton.down ? Theme.pressed : sortButton.hovered ? Theme.hover : Theme.surface
                        }
                        contentItem: Row {
                            spacing: 4
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                textFormat: Text.PlainText
                                text: sortButton.text
                                color: Theme.secondary
                                font.pixelSize: Theme.fontCaption
                                font.weight: Font.Medium
                            }
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                name: "sliders"
                                size: 12
                                color: Theme.muted
                            }
                        }
                    }
                    IconButton {
                        iconName: "refresh"
                        iconSize: 15
                        width: 28
                        height: 28
                        tip: Usage.refreshing ? qsTr("Atualizando…") : qsTr("Atualizar agora")
                        enabled: !Usage.refreshing
                        onClicked: Usage.refresh()
                    }
                }

                SegmentedTabs {
                    tabs: [
                        { key: "detailed", title: qsTr("Detalhado") },
                        { key: "compact", title: qsTr("Compacto") }
                    ]
                    current: root.mode
                    onPicked: key => root.mode = key
                }

                Repeater {
                    model: root.providers
                    AbstractButton {
                        id: line
                        required property var modelData
                        readonly property bool hasValue: modelData.percent >= 0
                        readonly property bool compact: root.mode === "compact"
                        readonly property bool open: root.detailAgent === modelData.agent
                        Layout.fillWidth: true
                        implicitHeight: compact ? 36 : 58
                        hoverEnabled: true
                        Accessible.name: modelData.name + ", "
                                         + (hasValue ? modelData.percentText : UsageText.stateText(modelData.state))
                        ToolTip.visible: hovered && !hasValue && modelData.detail !== ""
                        ToolTip.delay: 600
                        ToolTip.text: modelData.detail
                        onClicked: root.detailAgent = open ? "" : modelData.agent
                        background: Rectangle {
                            radius: Theme.radius
                            color: line.open ? Theme.surface : line.hovered ? Theme.sheet : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 10
                            Rectangle {
                                Layout.leftMargin: 6
                                implicitWidth: line.compact ? 24 : 32
                                implicitHeight: implicitWidth
                                radius: Theme.radiusSmall
                                color: Theme.sheet
                                ProviderLogo {
                                    anchors.centerIn: parent
                                    agent: line.modelData.agent
                                    size: line.compact ? 14 : 18
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 4
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        Layout.fillWidth: true
                                        textFormat: Text.PlainText
                                        text: UsageText.title(line.modelData.name, line.modelData.plan)
                                        color: Theme.text
                                        font.pixelSize: Theme.fontBody
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        visible: !line.compact && line.hasValue && text !== ""
                                        textFormat: Text.PlainText
                                        text: UsageText.resetText(line.modelData.resetIn)
                                        color: Theme.faint
                                        font.pixelSize: Theme.fontCaption
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: !line.compact
                                    spacing: 8
                                    UsageMeter {
                                        Layout.fillWidth: true
                                        visible: line.hasValue
                                        percent: line.modelData.percent
                                    }
                                    Text {
                                        Layout.fillWidth: !line.hasValue
                                        visible: !line.hasValue
                                        textFormat: Text.PlainText
                                        text: UsageText.stateText(line.modelData.state)
                                        color: Theme.faint
                                        font.pixelSize: Theme.fontCaption
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                            Text {
                                visible: line.hasValue || line.compact
                                textFormat: Text.PlainText
                                text: line.hasValue ? line.modelData.percentText
                                    : UsageText.stateText(line.modelData.state)
                                color: !line.hasValue ? Theme.faint
                                     : UsageText.level(line.modelData.percent) === 2 ? Theme.danger
                                     : UsageText.level(line.modelData.percent) === 1 ? Theme.warning
                                     : Theme.text
                                font.pixelSize: line.hasValue ? Theme.fontBody : Theme.fontCaption
                                font.weight: line.hasValue ? Font.DemiBold : Font.Normal
                                font.features: ({ "tnum": 1 })
                            }
                            Icon {
                                Layout.rightMargin: 6
                                name: "chevron-right"
                                size: 14
                                color: line.open ? Theme.text : Theme.muted
                            }
                        }
                    }
                }

                Text {
                    Layout.fillWidth: true
                    visible: root.providers.length === 0
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    text: qsTr("Nenhum provedor conectado.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontBody
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    implicitHeight: 1
                    color: Theme.border
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: Usage.refreshing ? qsTr("Atualizando…") : Usage.updatedText
                        color: Theme.faint
                        font.pixelSize: Theme.fontCaption
                        elide: Text.ElideRight
                    }
                    AppButton {
                        kind: "ghost"
                        implicitHeight: 30
                        leftPadding: 10
                        rightPadding: 10
                        font.pixelSize: Theme.fontBody
                        text: qsTr("Gerenciar Contas…")
                        onClicked: root.manageAccounts()
                    }
                }
            }
        }

        // --- Um provedor -------------------------------------------------------------------------
        UsageProviderPanel {
            id: side
            visible: root.detailAgent !== ""
            agent: root.detailAgent
            onDismiss: root.detailAgent = ""
            onManageAccounts: root.manageAccounts()
        }
    }
}
