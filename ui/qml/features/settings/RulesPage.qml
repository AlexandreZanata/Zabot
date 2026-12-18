import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Zabot

// Permissões lembradas (DEC-166): as regras criadas por "Sempre…" num pedido de aprovação, com
// o escopo de cada uma, e o botão para esquecer. Esquecer não desfaz o que já foi feito. Abaixo,
// as pastas que os agentes podem gravar fora do projeto (DEC-277): as do próprio agente, as que o
// sistema já configura (o cache do npm noutro disco) e as liberadas pelo dono, que pode
// acrescentar e remover.
Flickable {
    id: root
    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    Component.onCompleted: {
        Approvals.reloadRules()
        AgentFolders.reload()
    }

    function originText(origin) {
        switch (origin) {
        case "builtin":
            return qsTr("Do próprio agente")
        case "detected":
            return qsTr("Configurada no seu sistema")
        default:
            return qsTr("Liberada por você")
        }
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Pasta que os agentes podem gravar")
        onAccepted: AgentFolders.add(selectedFolder.toString())
    }

    ColumnLayout {
        id: column
        x: Math.max(32, (root.width - width) / 2)
        y: 32
        width: Math.min(820, root.width - 64)
        spacing: Theme.pad

        PageHeader {
            Layout.fillWidth: true
            heading: qsTr("Permissões lembradas")
            subtitle: qsTr("O que você permitiu ou negou para sempre num pedido de aprovação. Esquecer uma regra faz o agente perguntar de novo da próxima vez.")
        }

        Text {
            Layout.fillWidth: true
            Layout.topMargin: Theme.pad
            visible: Approvals.rules.length === 0
            text: qsTr("Nenhuma regra ainda. Use “Sempre…” num pedido de aprovação para não ser perguntado de novo.")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontBody
        }

        Repeater {
            model: Approvals.rules
            delegate: Rectangle {
                id: rule
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: row.implicitHeight + 24
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: (rule.modelData.effect === "allow" ? qsTr("Permitido") : qsTr("Negado"))
                                 + ": " + rule.modelData.title + ", " + rule.modelData.target
                RowLayout {
                    id: row
                    anchors.fill: parent
                    anchors.margins: 12
                    anchors.leftMargin: 16
                    spacing: Theme.pad
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: (rule.modelData.effect === "allow" ? qsTr("Permitir") : qsTr("Negar"))
                                  + " · " + rule.modelData.title
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: rule.modelData.effect === "allow" ? Theme.text : Theme.danger
                            font.pixelSize: Theme.fontChat
                            font.weight: Font.Medium
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: rule.modelData.target
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            color: Theme.muted
                            font.family: Theme.mono
                            font.pixelSize: Theme.fontSmall
                        }
                        Text {
                            text: rule.modelData.scopeText
                            textFormat: Text.PlainText
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    AppButton {
                        text: qsTr("Esquecer")
                        kind: "ghost"
                        Accessible.name: qsTr("Esquecer a regra: %1").arg(rule.modelData.title)
                        onClicked: Approvals.removeRule(rule.modelData.id)
                    }
                }
            }
        }

        PageHeader {
            Layout.fillWidth: true
            Layout.topMargin: Theme.pad * 2
            visible: AgentFolders.available
            heading: qsTr("Pastas dos agentes")
            subtitle: qsTr("Fora do projeto, os agentes só gravam nestas pastas. Se você guarda o cache do npm ou de outra ferramenta noutro disco, o zabot acha sozinho pelo ~/.npmrc e pelas variáveis do sistema; se um agente ainda cair por falta de permissão, o aviso oferece liberar a pasta.")
            AppButton {
                text: qsTr("Adicionar pasta")
                kind: "ghost"
                onClicked: folderDialog.open()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: AgentFolders.available
            spacing: Theme.pad
            AppTextField {
                id: typedFolder
                Layout.fillWidth: true
                placeholderText: qsTr("Ou digite o caminho, como /data/dev/caches/npm")
                font.family: Theme.mono
                font.pixelSize: Theme.fontSmall
                onAccepted: addTyped.clicked()
            }
            AppButton {
                id: addTyped
                text: qsTr("Liberar")
                enabled: typedFolder.text.trim() !== ""
                onClicked: {
                    if (AgentFolders.add(typedFolder.text.trim()))
                        typedFolder.text = ""
                }
            }
        }

        Repeater {
            model: AgentFolders.available ? AgentFolders.entries : []
            delegate: Rectangle {
                id: folder
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: folderRow.implicitHeight + 20
                radius: Theme.radius
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                Accessible.role: Accessible.ListItem
                Accessible.name: folder.modelData.path + ", " + root.originText(folder.modelData.origin)
                RowLayout {
                    id: folderRow
                    anchors.fill: parent
                    anchors.margins: 10
                    anchors.leftMargin: 16
                    spacing: Theme.pad
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: folder.modelData.path
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            color: folder.modelData.exists ? Theme.text : Theme.muted
                            font.family: Theme.mono
                            font.pixelSize: Theme.fontSmall
                        }
                        Text {
                            text: root.originText(folder.modelData.origin)
                                  + (folder.modelData.exists ? "" : " · " + qsTr("ainda não existe"))
                            textFormat: Text.PlainText
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    AppButton {
                        visible: folder.modelData.removable
                        text: qsTr("Remover")
                        kind: "ghost"
                        Accessible.name: qsTr("Remover a pasta: %1").arg(folder.modelData.path)
                        onClicked: AgentFolders.remove(folder.modelData.path)
                    }
                }
            }
        }
    }
}
