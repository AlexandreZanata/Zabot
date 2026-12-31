import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Team: who runs the session and who does each kind of work, with accounts of different subscriptions.
ScrollView {
    id: root
    contentWidth: availableWidth
    clip: true
    ColumnLayout {
        x: Math.max(24, (root.availableWidth - width) / 2)
        width: Math.min(900, root.availableWidth - 48)
        spacing: 18
        PageHeader {
            Layout.fillWidth: true
            Layout.topMargin: 26
            heading: qsTr("Equipe")
            subtitle: qsTr("Só quem comanda e quem faz o trabalho pesado são obrigatórios. Os outros papéis são opcionais.")
            AppComboBox {
                id: scope
                implicitWidth: 220
                Accessible.name: qsTr("Para qual projeto")
                emptyText: qsTr("Todos os projetos")
                items: Dev.projects.map(p => ({ id: p.project_id, name: p.name }))
            }
        }
        DevTeamEditor {
            Layout.fillWidth: true
            scope: scope.current === "" ? "global" : "project"
            scopeId: scope.current
        }
        Item {
            implicitHeight: 20
        }
    }
}
