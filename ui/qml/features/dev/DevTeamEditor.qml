import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// Who does each role: agent, account, model and effort, and the reserves in order. For every session
// (`scope` global), for a project or for one session.
ColumnLayout {
    id: root
    property string scope: "global"
    property string scopeId: ""
    /// The project of the session, when the scope is a session.
    property string projectId: ""
    /// Nothing was chosen in this scope: the team above shows, and the first change makes a copy of it here.
    property bool inherited: false
    property var entries: []
    /// Logins being asked for their models, and the ones that did not answer: {"agent space": true | "why"}.
    property var asking: ({})
    property var refused: ({})
    readonly property var agents: Dev.agents.filter(a => a.installed)
    spacing: 14

    function load() {
        const asked = scope + scopeId
        const levels = [{ scope: scope, scope_id: scopeId }]
        if (scope === "session" && projectId !== "")
            levels.push({ scope: "project", scope_id: projectId })
        if (scope !== "global")
            levels.push({ scope: "global", scope_id: "" })
        const look = at => Dev.call(root, "team/get", levels[at], (ok, r, why) => {
            if (asked !== root.scope + root.scopeId)
                return
            if (ok && r.entries.length === 0 && at + 1 < levels.length) {
                look(at + 1)
                return
            }
            root.inherited = at > 0
            root.entries = ok ? r.entries : []
        })
        look(0)
    }
    function save(next) {
        entries = next
        inherited = false
        Dev.call(root, "team/set", { scope: scope, scope_id: scopeId, entries: next }, (ok, r, why) => {
            if (!ok)
                Dev.failed(why)
            if (!ok || next.length === 0)
                load()
        })
    }
    function rowsOf(role) {
        return entries.map((e, i) => Object.assign({ at: i }, e)).filter(e => e.role === role)
    }
    function change(at, values) {
        const next = entries.slice()
        next[at] = Object.assign({}, next[at], values)
        save(next)
    }
    function add(role) {
        const used = rowsOf(role).map(e => e.agent)
        const agent = agents.find(a => !used.includes(a.agent) && a.separation !== "home") || agents.find(a => a.separation !== "home")
        if (!agent) {
            Dev.failed(qsTr("Nenhum agente instalado neste computador."))
            return
        }
        const failover = rowsOf(role).some(e => e.failover)
        save(entries.concat([{ role: role, agent: agent.agent, space_id: "", model: "", effort: "", ultracode: false, failover: failover }]))
    }
    function remove(at) {
        save(entries.filter((e, i) => i !== at))
    }
    function mark(where, key, value) {
        const next = Object.assign({}, where)
        next[key] = value
        return next
    }
    function askModels(agent, space) {
        const key = agent + " " + space
        if (asking[key])
            return
        asking = mark(asking, key, true)
        refused = mark(refused, key, undefined)
        Dev.call(root, "agents/models", { agent: agent, space_id: space }, (ok, r, why) => {
            asking = mark(asking, key, undefined)
            if (ok)
                Dev.refreshAgents()
            else
                refused = mark(refused, key, why)
        })
    }
    // The lists come by themselves: for each login in the team that was never asked, or not since yesterday.
    function askMissing() {
        for (const e of entries) {
            const agent = agents.find(a => a.agent === e.agent)
            const key = e.agent + " " + e.space_id
            if (!agent || refused[key] || (agent.separation === "home" && e.space_id === ""))
                continue
            const known = Labels.offer(agent, e.space_id)
            if (!known || Date.now() - known.asked_at_ms > 86400000)
                askModels(e.agent, e.space_id)
        }
    }
    onEntriesChanged: Qt.callLater(askMissing)
    onAgentsChanged: Qt.callLater(askMissing)
    onScopeChanged: Qt.callLater(load)
    onScopeIdChanged: Qt.callLater(load)
    onProjectIdChanged: Qt.callLater(load)
    Component.onCompleted: load()

    Rectangle {
        Layout.fillWidth: true
        visible: root.inherited
        implicitHeight: inheritedText.implicitHeight + 20
        radius: Theme.radiusSmall
        color: Theme.surface
        Text {
            id: inheritedText
            x: 12
            y: 10
            width: parent.width - 24
            wrapMode: Text.Wrap
            text: root.scope === "session" ? qsTr("Esta sessão usa a equipe do projeto. O que você mudar abaixo vale só aqui.")
                                           : qsTr("Este projeto usa a equipe padrão. O que você mudar abaixo vale só nele.")
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
        }
    }

    Repeater {
        model: Labels.roles
        Rectangle {
            id: role
            required property var modelData
            readonly property var rows: root.rowsOf(modelData.key)
            Layout.fillWidth: true
            implicitHeight: roleColumn.implicitHeight + 28
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border

            ColumnLayout {
                id: roleColumn
                x: 16
                y: 14
                width: parent.width - 32
                spacing: 10
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        RowLayout {
                            spacing: 8
                            Text {
                                text: role.modelData.title
                                color: Theme.text
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: !role.modelData.required ? qsTr("Opcional") : role.rows.length === 0 ? qsTr("Falta escolher") : ""
                                color: role.modelData.required ? Theme.warning : Theme.faint
                                font.pixelSize: Theme.fontCaption
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: role.rows.length === 0 && role.modelData.empty ? role.modelData.hint + " " + role.modelData.empty : role.modelData.hint
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                    }
                    AppButton {
                        implicitHeight: 32
                        leftPadding: 12
                        rightPadding: 12
                        font.pixelSize: Theme.fontSmall
                        kind: role.rows.length === 0 && role.modelData.required === true ? "primary" : "secondary"
                        iconName: "plus"
                        text: role.rows.length === 0 ? qsTr("Escolher") : qsTr("Reserva")
                        onClicked: root.add(role.modelData.key)
                    }
                }
                Repeater {
                    model: role.rows
                    ColumnLayout {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property var agent: Dev.agents.find(a => a.agent === modelData.agent) || ({ offers: ({}), separation: "single" })
                        readonly property var accounts: Dev.spaces.filter(s => s.accounts.some(a => a.agent === modelData.agent)).map(s => ({ id: s.space_id, name: s.name }))
                        readonly property var offer: Labels.offer(agent, modelData.space_id)
                        readonly property var model: Labels.model(agent, modelData.space_id, modelData.model)
                        readonly property string login: modelData.agent + " " + modelData.space_id
                        readonly property bool asking: root.asking[login] === true
                        readonly property string refused: root.refused[login] || ""
                        Layout.fillWidth: true
                        spacing: 6

                        // What was chosen for one model may not exist in another.
                        function pickModel(id) {
                            const next = Labels.model(agent, modelData.space_id, id)
                            const kept = next && next.efforts && next.efforts.some(e => e.id === modelData.effort)
                            root.change(modelData.at, { model: id, effort: kept ? modelData.effort : "", ultracode: !!modelData.ultracode && !!next && next.ultracode === true })
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                Layout.preferredWidth: 14
                                text: (row.index + 1) + "."
                                color: Theme.faint
                                font.pixelSize: Theme.fontSmall
                            }
                            AppComboBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 160
                                Accessible.name: qsTr("Agente")
                                items: root.agents.map(a => ({ id: a.agent, name: a.title }))
                                current: row.modelData.agent
                                onPicked: id => root.change(row.modelData.at, { agent: id, space_id: "", model: "", effort: "", ultracode: false })
                            }
                            AppComboBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 150
                                visible: row.accounts.length > 0 || row.agent.separation === "home"
                                Accessible.name: qsTr("Conta")
                                emptyText: row.agent.separation === "home" ? qsTr("Escolha um espaço") : qsTr("Conta do computador")
                                items: row.accounts
                                current: row.modelData.space_id
                                onPicked: id => root.change(row.modelData.at, { space_id: id })
                            }
                            AppComboBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 170
                                Accessible.name: qsTr("Modelo")
                                items: {
                                    const now = row.modelData.model
                                    const first = Labels.model(row.agent, row.modelData.space_id, "")
                                    const list = [{ id: "", name: qsTr("Modelo padrão"),
                                                    description: row.asking ? qsTr("Buscando os modelos deste agente…")
                                                                            : first && first.title ? qsTr("Hoje: %1").arg(first.title) : "" }]
                                    for (const m of row.offer ? row.offer.models : []) {
                                        if (m.id !== "")
                                            list.push({ id: m.id, name: Labels.modelName(m), description: m.description })
                                    }
                                    if (!list.some(m => m.id === now))
                                        list.push({ id: now, name: now, description: row.offer ? qsTr("Este agente não oferece mais este modelo nesta conta.") : "" })
                                    return list
                                }
                                current: row.modelData.model
                                onPicked: id => row.pickModel(id)
                                Component.onCompleted: popup.width = Qt.binding(() => Math.max(width, 300))
                            }
                            AppComboBox {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 120
                                visible: items.length > 1
                                Accessible.name: qsTr("Esforço")
                                items: {
                                    const m = row.model
                                    const now = row.modelData.effort
                                    const list = [{ id: "", name: qsTr("Esforço padrão"), description: m && m.effort ? qsTr("Hoje: %1").arg(Labels.effort(m.effort)) : "" }]
                                    for (const e of m && m.efforts ? m.efforts : [])
                                        list.push({ id: e.id, name: Labels.effort(e.id, e.title) })
                                    return list.some(e => e.id === now) ? list : list.concat([{ id: now, name: Labels.effort(now) }])
                                }
                                current: row.modelData.effort
                                onPicked: id => root.change(row.modelData.at, { effort: id })
                                Component.onCompleted: popup.width = Qt.binding(() => Math.max(width, 170))
                            }
                            IconButton {
                                iconName: "refresh"
                                active: row.asking
                                tip: row.asking ? qsTr("Buscando os modelos") : qsTr("Buscar de novo os modelos desta conta (não gasta cota)")
                                onClicked: root.askModels(row.modelData.agent, row.modelData.space_id)
                            }
                            IconButton {
                                iconName: "close"
                                tip: qsTr("Tirar da equipe")
                                onClicked: root.remove(row.modelData.at)
                            }
                        }
                        RowLayout {
                            Layout.leftMargin: 22
                            visible: !!row.modelData.ultracode || (row.model !== null && row.model.ultracode === true)
                            spacing: 8
                            AppSwitch {
                                id: ultracode
                                checked: !!row.modelData.ultracode
                                Accessible.name: "Ultracode"
                                onToggled: root.change(row.modelData.at, { ultracode: checked })
                            }
                            Text {
                                text: "Ultracode"
                                color: Theme.text
                                font.pixelSize: Theme.fontSmall
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("Abre vários agentes em cada tarefa, com qualquer esforço. Gasta bem mais cota.")
                                color: Theme.muted
                                font.pixelSize: Theme.fontSmall
                                wrapMode: Text.Wrap
                            }
                        }
                        Text {
                            readonly property bool homeless: row.agent.separation === "home" && row.modelData.space_id === ""
                            Layout.leftMargin: 22
                            Layout.fillWidth: true
                            visible: homeless || row.refused !== ""
                            textFormat: Text.PlainText
                            text: homeless ? qsTr("Este agente precisa de um espaço. Crie um em Contas e espaços e entre com a sua conta; os modelos aparecem aqui depois.")
                                           : qsTr("Não consegui buscar os modelos: %1").arg(row.refused)
                            color: Theme.warning
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                    }
                }
                RowLayout {
                    visible: role.rows.length > 1
                    spacing: 8
                    AppSwitch {
                        id: failover
                        checked: role.rows.length > 0 && role.rows.every(e => !!e.failover)
                        Accessible.name: failoverLabel.text
                        onToggled: {
                            const on = checked
                            root.save(root.entries.map(e => e.role === role.modelData.key ? Object.assign({}, e, { failover: on }) : e))
                        }
                    }
                    Text {
                        id: failoverLabel
                        text: qsTr("Passar para a próxima quando a primeira chegar ao limite")
                        color: Theme.secondary
                        font.pixelSize: Theme.fontSmall
                    }
                }
            }
        }
    }
    Text {
        readonly property var absent: Dev.agents.filter(a => !a.installed).map(a => a.title)
        Layout.fillWidth: true
        visible: Dev.agents.length > 0
        textFormat: Text.PlainText
        text: (absent.length > 0 ? qsTr("Não instalados neste computador: %1.").arg(absent.join(", ")) + "\n" : "")
              + qsTr("Freebuff ainda não pode entrar na equipe: a versão atual não aceita ser comandada por outro programa.")
        color: Theme.faint
        font.pixelSize: Theme.fontSmall
        wrapMode: Text.Wrap
    }
    AppButton {
        visible: root.scope !== "global" && !root.inherited
        kind: "ghost"
        text: root.scope === "session" ? qsTr("Voltar à equipe do projeto") : qsTr("Voltar à equipe padrão")
        onClicked: root.save([])
    }
}
