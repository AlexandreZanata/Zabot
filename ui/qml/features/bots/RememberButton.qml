import QtQuick
import QtQuick.Controls
import Zabot

// "Sempre..." ao lado de Aprovar (DEC-166): abre os escopos em que o pedido pode virar regra
// (`Approvals.pending[i].scopes`) e devolve o escolhido. Sem escopo aceito, some.
AppButton {
    id: root
    /// `[{id, text}]` do pedido.
    property var scopes: []
    /// Título do pedido, para o leitor de tela.
    property string title: ""
    signal chosen(string scope)

    visible: root.scopes.length > 0
    kind: "ghost"
    text: qsTr("Sempre…")
    Accessible.name: qsTr("Aprovar e lembrar: %1").arg(root.title)
    onClicked: menu.popup(root, 0, root.height)

    AppMenu {
        id: menu
        Instantiator {
            model: menu.opened ? root.scopes : []
            delegate: AppMenuItem {
                required property var modelData
                text: qsTr("Permitir: %1").arg(modelData.text)
                hint: modelData.id === "run" ? qsTr("até este trabalho acabar")
                    : modelData.id === "workspace" ? qsTr("nesta pasta de trabalho")
                    : qsTr("em qualquer pasta")
                onTriggered: root.chosen(modelData.id)
            }
            onObjectAdded: (index, object) => menu.insertItem(index, object)
            onObjectRemoved: (index, object) => menu.removeItem(object)
        }
    }
}
