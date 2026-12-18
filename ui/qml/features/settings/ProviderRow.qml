import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "ProviderStatus.js" as ProviderStatus

// Uma linha da lista de provedores (DEC-235): marca, nome, estado e a seta para o detalhe.
AbstractButton {
    id: root
    property var info: ({})
    property bool last: false
    property int rev: 0

    readonly property var status: {
        rev
        return Setup.available ? Setup.status(info.id) : ({})
    }
    readonly property var usage: {
        rev
        return Usage ? Usage.provider(info.id) : ({})
    }
    readonly property string email: {
        const accounts = usage.accounts || []
        for (let i = 0; i < accounts.length; ++i) {
            if (accounts[i].active && (accounts[i].email || "") !== "")
                return accounts[i].email
        }
        return accounts.length > 0 ? (accounts[0].email || "") : ""
    }

    /// O texto de estado, como na tela de provedores do dono.
    readonly property string stateText: ProviderStatus.text(info, status, email)

    signal open(string id)

    Component.onCompleted: {
        if (Setup.available)
            Setup.check(info.id)
    }
    Connections {
        target: Setup.available ? Setup : null
        function onStatusChanged(agent) {
            if (agent === root.info.id)
                root.rev++
        }
    }
    Connections {
        target: Usage
        function onChanged() {
            root.rev++
        }
    }

    implicitHeight: 64
    hoverEnabled: true
    Accessible.name: info.name
    onClicked: root.open(info.id)

    background: Rectangle {
        color: root.hovered ? Theme.raised : "transparent"
        radius: Theme.radiusSmall
        Rectangle {
            visible: !root.last
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            height: 1
            color: Theme.border
        }
    }
    contentItem: RowLayout {
        spacing: 14
        ProviderLogo {
            Layout.leftMargin: 18
            agent: root.info.id
            size: 22
            opacity: root.info.installed ? 1 : 0.8
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                textFormat: Text.PlainText
                text: root.info.name
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.Medium
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideRight
                text: root.stateText
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
        }
        Chip {
            visible: root.status.outdated === true
            tone: "warn"
            text: qsTr("Atualização necessária")
        }
        Icon {
            Layout.rightMargin: 16
            name: "chevron-right"
            size: 16
            color: Theme.muted
        }
    }
}
