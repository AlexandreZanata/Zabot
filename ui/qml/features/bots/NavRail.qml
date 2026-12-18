import QtQuick
import QtQuick.Layouts
import Zabot

// Trilho da esquerda: a marca e as áreas do app. `areas` diz quais existem; a de baixo é sempre
// as configurações.
Item {
    id: root
    property string area: "agents"
    property var areas: []
    signal go(string area)
    /// Pedidos de aprovação esperando o dono: selo na área dos agentes, de qualquer tela (DEC-132).
    readonly property int approvals: Approvals.pending.length

    implicitWidth: 60

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 10
        anchors.bottomMargin: 12
        spacing: 6

        Avatar {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 10
            size: 28
            icon: "flabot"
        }
        Repeater {
            model: root.areas
            IconButton {
                id: areaButton
                required property var modelData
                // Agentes: aprovações pendentes. Atividade: o que roda agora (auditoria 8 item 7).
                readonly property bool activity: modelData.key === "activity"
                readonly property int waiting: modelData.key === "agents" ? root.approvals
                                             : activity ? Activity.working + Activity.waiting : 0
                Layout.alignment: Qt.AlignHCenter
                implicitWidth: 42
                implicitHeight: 42
                corner: Theme.radius
                iconName: modelData.icon
                iconSize: 22
                tip: modelData.title + (waiting <= 0 ? ""
                                        : activity ? " (" + qsTr("%1 em andamento").arg(waiting) + ")"
                                        : " (" + waiting + " aprovação pendente" + (waiting > 1 ? "s)" : ")"))
                active: root.area === modelData.key
                Accessible.name: tip
                onClicked: root.go(modelData.key)
                Rectangle {
                    visible: areaButton.waiting > 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    width: Math.max(16, count.implicitWidth + 8)
                    height: 16
                    radius: 8
                    color: areaButton.activity && Activity.waiting === 0 ? Theme.accent : Theme.warning
                    Text {
                        id: count
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: areaButton.waiting > 99 ? "99+" : String(areaButton.waiting)
                        color: Theme.textOnAccent
                        font.pixelSize: Theme.fontMicro
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
        Item {
            Layout.fillHeight: true
        }
        IconButton {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: 42
            implicitHeight: 42
            corner: Theme.radius
            iconName: "settings"
            iconSize: 22
            tip: qsTr("Configurações")
            Accessible.name: tip
            active: root.area === "settings"
            onClicked: root.go("settings")
        }
    }
}
