import QtQuick
import QtQuick.Layouts
import Zabot

// Badge de uma menção (DEC-82): o avatar do agente ou a marca do app e o nome. Serve no campo de
// mensagem (com o botão de tirar) e dentro do balão do dono.
Rectangle {
    id: root
    /// `bot` ou `app`.
    property string kind: "app"
    property string mentionId: ""
    property string name: ""
    property bool removable: false
    signal removed

    // A marca e a cor vêm dos dados (bot ou conector), nunca do texto da mensagem.
    readonly property var botInfo: kind === "bot" ? (Bots.revision, Bots.bot(mentionId)) : ({})
    readonly property string appIcon: {
        if (kind !== "app")
            return ""
        Connectors.revision
        const all = Connectors.all()
        for (let i = 0; i < all.length; ++i) {
            if (all[i].id === mentionId)
                return all[i].icon || ""
        }
        return ""
    }

    implicitHeight: 26
    implicitWidth: row.implicitWidth + 14
    radius: height / 2
    color: Theme.badge

    RowLayout {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        x: 4
        spacing: 5

        Avatar {
            visible: root.kind === "bot"
            Layout.preferredWidth: 18
            Layout.preferredHeight: 18
            size: 18
            icon: root.botInfo.icon || "flabot"
            color: root.botInfo.color || ""
        }
        AppLogo {
            visible: root.kind === "app"
            size: 18
            icon: root.appIcon
        }
        Text {
            text: root.name
            textFormat: Text.PlainText
            color: Theme.badgeText
            font.pixelSize: Theme.fontSmall
            font.weight: Font.Medium
            elide: Text.ElideRight
            Layout.maximumWidth: 180
        }
        IconButton {
            visible: root.removable
            implicitWidth: 18
            implicitHeight: 18
            iconName: "close"
            iconSize: 10
            tip: qsTr("Tirar a menção")
            onClicked: root.removed()
        }
    }
}
