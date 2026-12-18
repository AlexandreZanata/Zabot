import QtQuick
import QtQuick.Layouts
import Zabot

// Aviso discreto no topo (DEC-239): "Versão X pronta · Reiniciar" ou, num build sem lançador,
// "Versão X disponível". Some na obrigatória (o bloqueio cobre tudo) e quando o dono fecha.
Rectangle {
    id: root
    signal openSettings()

    readonly property bool ready: Updates.phase === "ready" && Updates.canApply
    readonly property bool offered: Updates.phase === "available" && !Updates.canApply
    readonly property bool rolled: Updates.rolledBack !== ""
    visible: Updates.available && Updates.requirement !== "required" && !Updates.bannerDismissed
             && (ready || offered || rolled)
    implicitHeight: visible ? 40 : 0
    color: rolled && !ready ? Theme.warningTint : Theme.accentTint

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 8
        spacing: Theme.gap
        Icon {
            name: root.rolled && !root.ready ? "shield" : "arrow-up"
            size: 16
            color: root.rolled && !root.ready ? Theme.warning : Theme.accent
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            elide: Text.ElideRight
            color: Theme.text
            font.pixelSize: Theme.fontBody
            text: root.ready
                  ? (Updates.restartWhenIdle
                     ? qsTr("Versão %1 pronta. Reinicia quando os bots terminarem.").arg(Updates.latest)
                     : qsTr("Versão %1 pronta para instalar.").arg(Updates.latest))
                  : root.offered
                    ? qsTr("Versão %1 disponível.").arg(Updates.latest)
                    : qsTr("A versão %1 não abriu; o zabot voltou para a anterior.").arg(Updates.rolledBack)
        }
        AppButton {
            visible: root.ready && !Updates.restartWhenIdle
            kind: "primary"
            text: Updates.busy > 0 ? qsTr("Reiniciar quando terminarem") : qsTr("Reiniciar")
            onClicked: Updates.restart(false)
        }
        AppButton {
            kind: "ghost"
            text: qsTr("Detalhes")
            onClicked: root.openSettings()
        }
        IconButton {
            iconName: "close"
            tip: qsTr("Fechar aviso")
            onClicked: Updates.dismissBanner()
        }
    }
}
