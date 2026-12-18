import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Configurações do app: seções à esquerda, a página da seção à direita. Uma seção nova é uma
// linha em `sections` e um arquivo de página.
Item {
    id: root
    property string section: Ui.value("settings.section", "providers")
    onSectionChanged: Ui.setValue("settings.section", section)

    readonly property var sections: [
        { key: "providers", icon: "layers", title: qsTr("Provedores"), page: "ProvidersPage.qml" },
        { key: "background", icon: "clock", title: qsTr("Segundo plano"), page: "BackgroundPage.qml" },
        { key: "appearance", icon: "palette", title: qsTr("Aparência"), page: "AppearancePage.qml" },
        { key: "rules", icon: "shield", title: qsTr("Permissões"), page: "RulesPage.qml" },
        { key: "updates", icon: "refresh", title: qsTr("Atualizações"), page: "UpdatesPage.qml" }
    ]
    readonly property var current: sections.find(s => s.key === section) || sections[0]

    RowLayout {
        anchors.fill: parent
        spacing: 0

        ColumnLayout {
            Layout.preferredWidth: 240
            Layout.maximumWidth: 240
            Layout.fillHeight: true
            Layout.margins: Theme.pad
            spacing: 2
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 10
                Layout.topMargin: 8
                Layout.bottomMargin: 12
                text: qsTr("Configurações")
                color: Theme.text
                font.pixelSize: Theme.fontHeading
                font.weight: Font.DemiBold
            }
            Repeater {
                model: root.sections
                ItemDelegate {
                    id: entry
                    required property var modelData
                    readonly property bool chosen: modelData.key === root.current.key
                    Layout.fillWidth: true
                    implicitHeight: 40
                    hoverEnabled: true
                    onClicked: root.section = modelData.key
                    background: Rectangle {
                        radius: Theme.radius
                        color: entry.chosen ? Theme.surface : entry.hovered ? Theme.sheet : "transparent"
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        Icon {
                            Layout.leftMargin: 4
                            name: entry.modelData.icon
                            size: 18
                            color: entry.chosen ? Theme.text : Theme.muted
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: entry.modelData.title
                            color: Theme.text
                            font.pixelSize: Theme.fontChat
                            font.weight: entry.chosen ? Font.DemiBold : Font.Normal
                        }
                    }
                }
            }
            Item {
                Layout.fillHeight: true
            }
        }
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: Theme.border
        }
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            source: root.current.page
        }
    }
}
