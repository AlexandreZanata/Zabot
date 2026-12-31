import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// Disk: what the dev mode uses, the limit, the receipts of what was deleted and the leftovers of other tools.
ScrollView {
    id: root
    contentWidth: availableWidth
    clip: true
    signal opened(string sessionId)
    property var items: []
    property bool scanned: false
    property bool scanning: false
    property bool cleaning: false
    property var chosen: ({})
    readonly property var picked: items.filter(i => i.removable && chosen[i.path] === true)
    readonly property real pickedBytes: picked.reduce((sum, i) => sum + i.bytes, 0)
    property var options: ({})
    onVisibleChanged: if (visible) Dev.refreshDisk()
    Component.onCompleted: Dev.call(root, "dev_settings/get", {}, (ok, r, why) => options = ok ? r : ({}))
    function setOption(key, value) {
        const change = {}
        change[key] = value
        Dev.call(root, "dev_settings/set", change, (ok, r, why) => {
            if (ok)
                options = r
            else
                Dev.failed(why)
            Dev.refreshDisk()
        })
    }

    function clean(params) {
        cleaning = true
        Dev.call(root, "disk/clean", params, (ok, r, why) => {
            cleaning = false
            if (!ok) {
                Dev.failed(why)
                return
            }
            const kept = r.results.filter(x => !x.removed)
            result = qsTr("%1 liberados.").arg(Labels.size(r.freed_bytes))
                   + (kept.length > 0 ? "\n" + kept.map(x => x.path + ": " + x.reason).join("\n") : "")
            if (params.paths)
                scan()
        })
    }
    property string result: ""
    function scan() {
        scanning = true
        Dev.call(root, "disk/scan", {}, (ok, r, why) => {
            scanning = false
            scanned = ok
            chosen = ({})
            items = ok ? r.items.slice().sort((a, b) => b.bytes - a.bytes) : []
            if (!ok)
                Dev.failed(why)
        })
    }

    ConfirmDialog {
        id: cleanDialog
        heading: qsTr("Apagar %1 pasta(s)?").arg(payload ? payload.paths.length : 0)
        message: qsTr("São %1. O commit de cada uma é conferido no GitHub de novo antes de apagar, e o arquivo que o git ignora e ninguém recria vai para uma pasta de espera por 7 dias.")
                 .arg(Labels.size(root.pickedBytes))
        confirmText: qsTr("Apagar")
        destructive: true
        onConfirmed: data => root.clean({ paths: data.paths })
    }

    component Setting: RowLayout {
        property string title
        property string hint: ""
        Layout.fillWidth: true
        spacing: 16
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Text {
                Layout.fillWidth: true
                text: parent.parent.title
                color: Theme.text
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
            Text {
                Layout.fillWidth: true
                visible: text !== ""
                text: parent.parent.hint
                color: Theme.muted
                font.pixelSize: Theme.fontCaption
                wrapMode: Text.Wrap
            }
        }
    }
    component Line: RowLayout {
        property string title
        property string value
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: parent.title
            color: Theme.secondary
            font.pixelSize: Theme.fontSmall
        }
        Text {
            text: parent.value
            color: Theme.text
            font.pixelSize: Theme.fontSmall
        }
    }

    ColumnLayout {
        x: Math.max(24, (root.availableWidth - width) / 2)
        width: Math.min(820, root.availableWidth - 48)
        spacing: 14
        PageHeader {
            Layout.fillWidth: true
            Layout.topMargin: 26
            heading: qsTr("Disco")
            subtitle: qsTr("Depois de cada entrega, o Zabot confere o GitHub e a memória e apaga a cópia temporária.")
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: usage.implicitHeight + 32
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            ColumnLayout {
                id: usage
                x: 16
                y: 16
                width: parent.width - 32
                spacing: 10
                Text {
                    text: qsTr("%1 de %2 usados pelo modo dev").arg(Labels.size(Dev.disk.used_bytes)).arg(Labels.size(Dev.disk.limit_bytes))
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 6
                    radius: 3
                    color: Theme.hover
                    Rectangle {
                        width: parent.width * Math.min(1, (Dev.disk.used_bytes || 0) / (Dev.disk.limit_bytes || 1))
                        height: parent.height
                        radius: 3
                        color: Dev.disk.used_bytes > Dev.disk.limit_bytes ? Theme.warning : Theme.accent
                    }
                }
                Line {
                    title: qsTr("Cópias temporárias")
                    value: Labels.size(Dev.disk.slots_bytes)
                }
                Line {
                    title: qsTr("Caches de build, usados por todos os projetos")
                    value: Labels.size(Dev.disk.caches_bytes)
                }
                Line {
                    title: qsTr("Em espera por 7 dias")
                    value: Labels.size(Dev.disk.holding_bytes)
                }
                Line {
                    title: qsTr("Memória dos projetos")
                    value: Labels.size(Dev.disk.memory_bytes)
                }
                Line {
                    title: qsTr("Livre no disco")
                    value: Labels.size(Dev.disk.free_bytes)
                }
                RowLayout {
                    spacing: 8
                    AppButton {
                        implicitHeight: 34
                        enabled: !root.cleaning
                        text: root.cleaning ? qsTr("Limpando") : qsTr("Limpar cópias paradas")
                        onClicked: root.clean({ own: true })
                    }
                    AppButton {
                        implicitHeight: 34
                        kind: "ghost"
                        enabled: !root.cleaning && Dev.disk.caches_bytes > 0
                        text: qsTr("Limpar caches")
                        onClicked: root.clean({ caches: true })
                    }
                }
                Text {
                    Layout.fillWidth: true
                    visible: root.result !== ""
                    textFormat: Text.PlainText
                    text: root.result
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
            }
        }

        SectionLabel {
            text: qsTr("Ajustes")
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: settings.implicitHeight + 32
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
            ColumnLayout {
                id: settings
                x: 16
                y: 16
                width: parent.width - 32
                spacing: 10
                Setting {
                    title: qsTr("Limite de espaço")
                    hint: qsTr("Ao passar daqui, o Zabot apaga primeiro os caches mais antigos.")
                    AppComboBox {
                        implicitWidth: 150
                        Accessible.name: qsTr("Limite de espaço")
                        items: [5, 10, 15, 30, 50, 100].map(n => ({ id: String(n), name: n + " GB" }))
                        current: String(root.options["disk.limit_gb"] || "")
                        onPicked: id => root.setOption("disk.limit_gb", Number(id))
                    }
                }
                Setting {
                    title: qsTr("Cópias temporárias por projeto")
                    hint: qsTr("Quantas tarefas podem editar o mesmo projeto ao mesmo tempo, além da pasta do projeto.")
                    AppComboBox {
                        implicitWidth: 150
                        Accessible.name: qsTr("Cópias temporárias por projeto")
                        items: [1, 2, 3, 4].map(n => ({ id: String(n), name: String(n) }))
                        current: String(root.options["disk.max_slots"] || "")
                        onPicked: id => root.setOption("disk.max_slots", Number(id))
                    }
                }
                Setting {
                    title: qsTr("Abrir o pull request como rascunho")
                    AppSwitch {
                        checked: root.options["deliver.draft"] === true
                        Accessible.name: qsTr("Abrir o pull request como rascunho")
                        onToggled: root.setOption("deliver.draft", checked)
                    }
                }
                Setting {
                    title: qsTr("Limpar a pasta do projeto depois de entregar")
                    hint: qsTr("As alterações entregues saem da pasta e ficam só na branch do GitHub, até você integrar o pull request.")
                    AppSwitch {
                        checked: root.options["deliver.restore_folder"] === true
                        Accessible.name: qsTr("Limpar a pasta do projeto depois de entregar")
                        onToggled: root.setOption("deliver.restore_folder", checked)
                    }
                }
                Setting {
                    title: qsTr("Revisar a memória toda semana")
                    hint: qsTr("O modelo do papel Memória aponta o que se repete, se contradiz ou ficou velho. Gasta cota.")
                    AppSwitch {
                        checked: root.options["memory.weekly_review"] === true
                        Accessible.name: qsTr("Revisar a memória toda semana")
                        onToggled: root.setOption("memory.weekly_review", checked)
                    }
                }
            }
        }

        SectionLabel {
            text: qsTr("Sobras de outras ferramentas")
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Worktrees deixados por Claude Code, Codex, Cursor, OpenCode e outros. Procurar não apaga nada; você escolhe o que sai.")
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            AppButton {
                implicitHeight: 34
                iconName: "search"
                enabled: !root.scanning && !root.cleaning
                text: root.scanning ? qsTr("Procurando") : root.scanned ? qsTr("Procurar de novo") : qsTr("Procurar")
                onClicked: root.scan()
            }
            AppButton {
                visible: root.items.some(i => i.removable)
                implicitHeight: 34
                kind: "ghost"
                text: root.picked.length > 0 ? qsTr("Desmarcar") : qsTr("Marcar os que podem sair")
                onClicked: {
                    const next = {}
                    if (root.picked.length === 0) {
                        for (const i of root.items.filter(i => i.removable))
                            next[i.path] = true
                    }
                    root.chosen = next
                }
            }
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                visible: root.picked.length > 0
                implicitHeight: 34
                kind: "danger"
                enabled: !root.cleaning
                text: qsTr("Apagar %1 (%2)").arg(root.picked.length).arg(Labels.size(root.pickedBytes))
                onClicked: cleanDialog.ask({ paths: root.picked.map(i => i.path) })
            }
        }
        Text {
            visible: root.scanned && root.items.length === 0
            text: qsTr("Nada encontrado.")
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }
        ListView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(420, contentHeight)
            visible: root.items.length > 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.items
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                id: item
                required property var modelData
                width: ListView.view.width - 12
                height: 48
                spacing: 10
                AppSwitch {
                    enabled: item.modelData.removable
                    checked: root.chosen[item.modelData.path] === true
                    Accessible.name: item.modelData.path
                    onToggled: {
                        const next = Object.assign({}, root.chosen)
                        next[item.modelData.path] = checked
                        root.chosen = next
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: item.modelData.path
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideMiddle
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: item.modelData.tool + " · " + (item.modelData.removable ? qsTr("limpo e já no GitHub") : item.modelData.reason)
                        color: item.modelData.removable ? Theme.success : Theme.faint
                        font.pixelSize: Theme.fontCaption
                        elide: Text.ElideRight
                    }
                }
                Text {
                    text: Labels.ago(item.modelData.last_used_ms)
                    color: Theme.faint
                    font.pixelSize: Theme.fontCaption
                }
                Text {
                    Layout.preferredWidth: 64
                    horizontalAlignment: Text.AlignRight
                    text: Labels.size(item.modelData.bytes)
                    color: Theme.text
                    font.pixelSize: Theme.fontSmall
                }
            }
        }

        SectionLabel {
            visible: receipts.count > 0
            text: qsTr("Recibos")
        }
        Repeater {
            id: receipts
            model: (Dev.disk.receipts || []).slice(0, 20)
            RowLayout {
                id: receipt
                required property var modelData
                Layout.fillWidth: true
                spacing: 10
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: receipt.modelData.remote_branch + "  " + receipt.modelData.commit_sha.slice(0, 8)
                    color: Theme.secondary
                    font.family: Theme.mono
                    font.pixelSize: Theme.fontCaption
                    elide: Text.ElideRight
                }
                Text {
                    text: Labels.ago(receipt.modelData.created_at_ms)
                    color: Theme.faint
                    font.pixelSize: Theme.fontCaption
                }
                AppButton {
                    implicitHeight: 28
                    leftPadding: 10
                    rightPadding: 10
                    font.pixelSize: Theme.fontCaption
                    kind: "ghost"
                    text: qsTr("Reabrir")
                    onClicked: Dev.call(root, "sessions/reopen", { receipt_id: receipt.modelData.receipt_id }, (ok, r, why) => {
                        if (ok)
                            root.opened(r.session_id)
                        else
                            Dev.failed(why)
                    })
                }
                Chip {
                    text: receipt.modelData.mode !== "temporary" ? qsTr("Entregue") : receipt.modelData.cleaned_at_ms ? qsTr("Pasta apagada") : qsTr("Falta limpar")
                    tone: receipt.modelData.cleaned_at_ms || receipt.modelData.mode !== "temporary" ? "good" : "warn"
                }
            }
        }
        Item {
            implicitHeight: 24
        }
    }
}
