import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "../../../routines/RoutineLabels.js" as Labels

// O que as rotinas do agente gastaram, contra os tetos dele, e as últimas execuções.
Item {
    id: root
    property string title: "Uso"
    property string botId: ""
    readonly property var usage: {
        Routines.revision
        Bots.revision
        return Routines.usage(botId)
    }
    readonly property var runs: usage.runs || []

    function count(n) {
        return Number(n || 0).toLocaleString(Qt.locale(), "f", 0)
    }

    // Uma medida contra o teto: rótulo, "usado de teto" e a barra.
    component Meter: ColumnLayout {
        id: meter
        property string label: ""
        property real used: 0
        property real cap: 0
        property string hint: ""
        readonly property real share: cap > 0 ? Math.min(1, used / cap) : 0
        Layout.fillWidth: true
        Layout.margins: Theme.pad
        spacing: 6
        RowLayout {
            Layout.fillWidth: true
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: meter.label
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.Medium
                elide: Text.ElideRight
            }
            Text {
                textFormat: Text.PlainText
                text: root.count(meter.used) + " de " + root.count(meter.cap)
                color: Theme.muted
                font.pixelSize: Theme.fontBody
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 6
            radius: height / 2
            color: Theme.hover
            Rectangle {
                width: parent.width * meter.share
                height: parent.height
                radius: height / 2
                color: meter.share >= 1 ? Theme.danger : meter.share >= 0.8 ? Theme.warning : Theme.accent
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: meter.hint !== ""
            text: meter.hint
            color: Theme.faint
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Theme.gap

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                Layout.bottomMargin: 0
                wrapMode: Text.Wrap
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                text: qsTr("O consumo das rotinas deste agente contra os tetos dele. As conversas não entram nesta conta. Os tetos mudam em Regras › Avançado.")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Meter {
                    label: qsTr("Tokens hoje")
                    used: root.usage.tokensToday || 0
                    cap: root.usage.dailyTokens || 0
                    hint: qsTr("No teto, as rotinas param até o dia virar no fuso do agente.")
                }
                SettingDivider {}
                Meter {
                    label: qsTr("Execuções na última hora")
                    used: root.usage.runsLastHour || 0
                    cap: root.usage.runsPerHour || 0
                }
                SettingDivider {}
                Meter {
                    label: qsTr("Falhas seguidas")
                    used: root.usage.failures || 0
                    cap: root.usage.maxFailures || 0
                    hint: qsTr("No teto, o zabot pausa as rotinas do agente e avisa.")
                }
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: qsTr("Últimas execuções")
            }
            Text {
                textFormat: Text.PlainText
                visible: root.runs.length === 0
                Layout.leftMargin: Theme.pad + 2
                text: qsTr("Nenhuma rotina deste agente rodou ainda.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
            Repeater {
                model: root.runs
                Rectangle {
                    id: run
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.pad
                    Layout.rightMargin: Theme.pad
                    implicitHeight: line.implicitHeight + 2 * Theme.pad
                    radius: Theme.radiusSmall
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.border
                    ColumnLayout {
                        id: line
                        x: Theme.pad
                        y: Theme.pad
                        width: parent.width - 2 * Theme.pad
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.gap
                            Text {
                                Layout.fillWidth: true
                                text: run.modelData.routine
                                textFormat: Text.PlainText
                                color: Theme.text
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.Medium
                                elide: Text.ElideRight
                            }
                            Chip {
                                tone: Labels.tone(run.modelData.state)
                                text: Labels.state(run.modelData.state)
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: run.modelData.when + "  ·  " + Labels.cause(run.modelData.cause)
                                + (run.modelData.duration !== "" ? "  ·  " + run.modelData.duration : "")
                                + (run.modelData.tokens > 0 ? "  ·  " + root.count(run.modelData.tokens) + " tokens" : "")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }
            }
            Item {
                Layout.preferredHeight: Theme.pad
            }
        }
    }
}
