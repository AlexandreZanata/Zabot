import QtQuick
import Zabot

// Painel do navegador (DEC-89). O navegador interno (`BrowserView.qml`, Qt WebEngine) só é carregado
// aqui, quando o painel abre: até lá o Chromium não sobe e não ocupa memória. Voltar do painel o
// destrói. Trocar de bot recria a tela com o perfil do outro bot. Sem WebEngine no build, o endereço
// abre no navegador do sistema.
Item {
    id: root
    property string title: ""
    property string botId: ""
    property var bot: ({})

    onBotIdChanged: {
        // O perfil vale antes da primeira página: outro bot, outra tela.
        loader.active = false
        loader.active = botId !== ""
    }

    Loader {
        id: loader
        objectName: "browserLoader"
        anchors.fill: parent
        active: root.botId !== ""
        source: App.webEngine ? "BrowserView.qml" : "SystemBrowserPanel.qml"
        onLoaded: {
            if (App.webEngine) {
                item.botId = Qt.binding(() => root.botId)
                item.bot = Qt.binding(() => root.bot)
            }
        }
        onStatusChanged: if (status === Loader.Error) console.warn("navegador: a tela não carregou")
    }

    Connections {
        target: App.webEngine ? loader.item : null
        ignoreUnknownSignals: true
        function onToast(message) {
            toast.show(message)
        }
    }

    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.pad
    }
}
