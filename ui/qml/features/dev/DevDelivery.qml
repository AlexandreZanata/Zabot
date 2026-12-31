import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// Delivery: sends to GitHub, opens the pull request and follows its checks. The temporary copy is deleted
// after GitHub and the memory confirm (ADR-0023).
ScrollView {
    id: root
    property string sessionId
    property var info: ({})
    property var project: ({})
    property var pull: ({})
    property string error: ""
    property bool conflict: false
    property bool sending: false
    readonly property bool linked: (project.github_repo || "") !== "" || (project.remote_url || "") !== ""
    readonly property var checks: pull.statusCheckRollup || []
    contentWidth: availableWidth
    clip: true

    function loadPull() {
        if (!visible || (info.pr_url || "") === "") {
            pull = ({})
            return
        }
        const asked = sessionId
        Dev.call(root, "sessions/pull_request", { session_id: asked }, (ok, r, why) => {
            if (asked === root.sessionId && ok)
                root.pull = r
        })
    }
    function deliver(everything) {
        sending = true
        error = ""
        Dev.call(root, "sessions/deliver", { session_id: sessionId, title: titleField.text.trim() || info.title, summary: summary.text.trim(),
                                             draft: draft.checked, include_everything: everything === true }, (ok, r, why) => {
            sending = false
            conflict = !ok && r.conflict === true
            error = ok ? "" : why
            if (ok)
                summary.text = ""
        })
    }
    function checkTone(c) {
        const s = (c.conclusion || c.state || c.status || "").toUpperCase()
        return s === "SUCCESS" || s === "NEUTRAL" || s === "SKIPPED" ? "good" : ["FAILURE", "ERROR", "TIMED_OUT", "CANCELLED", "ACTION_REQUIRED"].includes(s) ? "bad" : "warn"
    }
    onSessionIdChanged: {
        titleField.text = ""
        summary.text = ""
        error = ""
        conflict = false
        pull = ({})
        loadPull()
    }
    onVisibleChanged: loadPull()
    readonly property string prUrl: info.pr_url || ""
    onPrUrlChanged: loadPull()

    ColumnLayout {
        x: 16
        width: root.availableWidth - 32
        spacing: 12

        Item {
            implicitHeight: 2
        }
        Text {
            Layout.fillWidth: true
            visible: !root.linked
            wrapMode: Text.Wrap
            text: qsTr("Este projeto não está ligado a um repositório do GitHub. Crie o repositório no GitHub e adicione o remoto “origin” à pasta.")
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.linked && root.info.has_changes === true
            spacing: 10
            SectionLabel {
                text: qsTr("Entregar ao GitHub")
            }
            AppTextField {
                id: titleField
                Layout.fillWidth: true
                placeholderText: root.info.title || qsTr("Título")
                Accessible.name: qsTr("Título da entrega")
            }
            AppTextArea {
                id: summary
                Layout.fillWidth: true
                implicitHeight: 96
                placeholder: qsTr("O que mudou e por quê (opcional)")
            }
            RowLayout {
                spacing: 8
                AppSwitch {
                    id: draft
                    Component.onCompleted: Dev.call(draft, "dev_settings/get", {}, (ok, r, why) => checked = ok && r["deliver.draft"] === true)
                    Accessible.name: qsTr("Abrir como rascunho")
                }
                Text {
                    text: qsTr("Abrir o pull request como rascunho")
                    color: Theme.secondary
                    font.pixelSize: Theme.fontSmall
                }
            }
            AppButton {
                Layout.fillWidth: true
                kind: "primary"
                iconName: "upload"
                enabled: !root.sending && !Labels.busy(root.info.state)
                text: root.sending ? qsTr("Enviando") : qsTr("Entregar")
                onClicked: root.deliver(false)
            }
        }
        Text {
            Layout.fillWidth: true
            visible: root.error !== ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: root.error
            color: Theme.danger
            font.pixelSize: Theme.fontSmall
        }
        AppButton {
            visible: root.conflict
            text: qsTr("Entregar tudo junto")
            onClicked: root.deliver(true)
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: (root.info.branch || "") !== ""
            spacing: 8
            SectionLabel {
                text: qsTr("Última entrega")
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: (root.info.branch || "") + "  " + (root.info.delivered_commit || "").slice(0, 8)
                color: Theme.secondary
                font.family: Theme.mono
                font.pixelSize: Theme.fontCaption
                wrapMode: Text.WrapAnywhere
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.prUrl !== ""
                spacing: 8
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.pull.number ? "#" + root.pull.number + " " + root.pull.title : root.prUrl
                    color: Theme.text
                    font.pixelSize: Theme.fontBody
                    wrapMode: Text.Wrap
                }
                Chip {
                    visible: root.pull.state !== undefined
                    text: root.pull.state === "MERGED" ? qsTr("Integrado") : root.pull.state === "CLOSED" ? qsTr("Fechado") : root.pull.isDraft ? qsTr("Rascunho") : qsTr("Aberto")
                    tone: root.pull.state === "MERGED" ? "good" : root.pull.state === "CLOSED" ? "bad" : "neutral"
                }
            }
            Repeater {
                model: root.checks
                RowLayout {
                    id: check
                    required property var modelData
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: check.modelData.name || check.modelData.context || ""
                        color: Theme.secondary
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                    Chip {
                        readonly property string tone_: root.checkTone(check.modelData)
                        text: tone_ === "good" ? qsTr("Passou") : tone_ === "bad" ? qsTr("Falhou") : qsTr("Rodando")
                        tone: tone_
                    }
                }
            }
            RowLayout {
                visible: root.prUrl !== ""
                spacing: 8
                AppButton {
                    implicitHeight: 32
                    iconName: "external"
                    text: qsTr("Abrir no GitHub")
                    onClicked: Actions.openWeb(root.prUrl)
                }
                AppButton {
                    implicitHeight: 32
                    kind: "ghost"
                    iconName: "refresh"
                    text: qsTr("Atualizar")
                    onClicked: root.loadPull()
                }
            }
        }
        Text {
            Layout.fillWidth: true
            visible: root.linked && root.info.has_changes !== true && (root.info.branch || "") === ""
            wrapMode: Text.Wrap
            text: qsTr("Quando houver alterações, você envia daqui. O Zabot cria a branch direto no GitHub, registra a memória e apaga a cópia temporária.")
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }
        Item {
            implicitHeight: 12
        }
    }
}
