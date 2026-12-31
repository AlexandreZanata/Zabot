import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// Adds a project: from the GitHub list or from a folder of this computer.
DevDialog {
    id: root
    signal added(var project)
    property string tab: "github"
    property var repositories: []
    property bool loading: false
    property string error: ""
    property string pending: ""
    wide: 640
    heading: qsTr("Adicionar projeto")
    subtitle: tab === "github" ? qsTr("O repositório só é baixado quando você manda a primeira mensagem.")
                               : qsTr("O Zabot usa a pasta como ela está. Nada é copiado.")

    function start() {
        error = ""
        pending = ""
        query.text = ""
        open()
        load(false)
    }
    function load(refresh) {
        if (tab !== "github")
            return
        loading = true
        const words = query.text
        Dev.call(root, "github/repositories", { account: account.current, query: words, refresh: refresh }, (ok, r, why) => {
            if (words !== query.text)
                return
            loading = false
            error = ok ? "" : why
            repositories = ok ? r.repositories.slice(0, 200) : []
        })
    }
    function add(params) {
        error = ""
        Dev.call(root, "projects/add", params, (ok, r, why) => {
            if (ok) {
                close()
                added(r)
                return
            }
            error = why
            pending = r.needs_init ? params.path : ""
        })
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Pasta do projeto")
        onAccepted: root.add({ path: Dev.localPath(selectedFolder), allow_write: allow.checked })
    }

    RowLayout {
        Layout.fillWidth: true
        SegmentedTabs {
            tabs: [{ key: "github", title: qsTr("Do GitHub") }, { key: "folder", title: qsTr("Pasta do computador") }]
            current: root.tab
            onPicked: key => {
                root.tab = key
                root.error = ""
                root.load(false)
            }
        }
        Item {
            Layout.fillWidth: true
        }
        AppComboBox {
            id: account
            visible: root.tab === "github" && items.length > 1
            implicitWidth: 180
            Accessible.name: qsTr("Conta do GitHub")
            items: (Dev.github.accounts || []).map(a => ({ id: a.account, name: a.account }))
            current: {
                const active = (Dev.github.accounts || []).find(a => a.active)
                return active ? active.account : ""
            }
            onPicked: root.load(false)
        }
    }

    ColumnLayout {
        visible: root.tab === "github"
        Layout.fillWidth: true
        spacing: 8
        AppTextField {
            id: query
            Layout.fillWidth: true
            placeholderText: qsTr("Buscar repositório")
            onTextChanged: queryTimer.restart()
            Timer {
                id: queryTimer
                interval: 200
                onTriggered: root.load(false)
            }
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: 360
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.repositories
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: repo
                required property var modelData
                width: ListView.view.width - 10
                implicitHeight: 52
                hoverEnabled: true
                Accessible.name: modelData.full_name
                onClicked: root.add({ github_repo: modelData.full_name, github_account: account.current })
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: repo.hovered ? Theme.hover : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: repo.modelData.full_name
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.Medium
                            elide: Text.ElideMiddle
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text !== ""
                            textFormat: Text.PlainText
                            text: repo.modelData.description || ""
                            color: Theme.muted
                            font.pixelSize: Theme.fontCaption
                            elide: Text.ElideRight
                        }
                    }
                    Chip {
                        visible: repo.modelData.private === true
                        text: qsTr("Privado")
                    }
                    Text {
                        Layout.rightMargin: 10
                        text: Labels.ago(Date.parse(repo.modelData.pushed_at))
                        color: Theme.faint
                        font.pixelSize: Theme.fontCaption
                    }
                }
            }
            Text {
                anchors.centerIn: parent
                visible: root.repositories.length === 0 && root.error === ""
                text: root.loading ? qsTr("Lendo os repositórios") : qsTr("Nenhum repositório encontrado.")
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    ColumnLayout {
        visible: root.tab === "folder"
        Layout.fillWidth: true
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            AppSwitch {
                id: allow
                checked: true
                Accessible.name: allowLabel.text
            }
            Text {
                id: allowLabel
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Deixar os agentes editarem esta pasta. Desligado, eles trabalham em uma cópia temporária.")
                color: Theme.secondary
                font.pixelSize: Theme.fontSmall
            }
        }
        AppButton {
            kind: "primary"
            iconName: "folder"
            text: qsTr("Escolher a pasta")
            onClicked: folderDialog.open()
        }
    }

    Text {
        Layout.fillWidth: true
        visible: root.error !== ""
        textFormat: Text.PlainText
        text: root.error
        color: Theme.danger
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
    }
    AppButton {
        visible: root.pending !== ""
        text: qsTr("Preparar a pasta com git")
        onClicked: root.add({ path: root.pending, init: true, allow_write: allow.checked })
    }
}
