import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Uma rotina do agente aberto, dentro do painel dele: o formulário, o disparo manual e o histórico.
// A rotina nova já nasce deste agente; não há escolha de dono aqui.
Item {
    id: root
    property string title: creating ? "Nova rotina" : "Rotina"
    property string botId: ""
    property string routineId: ""
    property bool creating: false

    Component.onCompleted: editor.load(creating ? Routines.blank() : Routines.routine(botId, routineId))

    Connections {
        target: Routines
        function onSaved(bot, id) {
            if (bot !== root.botId || (!root.creating && id !== root.routineId))
                return
            root.creating = false
            root.routineId = id
            editor.load(Routines.routine(bot, id))
        }
        function onRemoved(bot, id) {
            if (bot === root.botId && id === root.routineId && root.StackView.view)
                root.StackView.view.pop()
        }
    }

    RoutineEditor {
        id: editor
        anchors.fill: parent
        compact: true
        showBot: false
        creating: root.creating
        bot: root.botId
        routineId: root.routineId
    }
}
