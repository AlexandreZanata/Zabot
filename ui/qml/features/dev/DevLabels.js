.pragma library

// Two roles are enough. `empty` says who does the work of an optional one that nobody was chosen for.
const roles = [
    { key: "orchestrator", title: "Quem comanda", required: true, missing: "quem comanda",
      hint: "Conversa com você, divide o trabalho e junta o resultado." },
    { key: "heavy", title: "Trabalho pesado", required: true, missing: "quem faz o trabalho pesado",
      hint: "Partes difíceis: arquitetura, mudanças grandes, erros complicados." },
    { key: "implement", title: "Trabalho leve", hint: "Partes simples e repetitivas, em um modelo mais barato.",
      empty: "Vazio: fica com quem faz o trabalho pesado." },
    { key: "review", title: "Revisão", hint: "Lê o resultado antes da entrega. De preferência, outra empresa.",
      empty: "Vazio: fica com quem faz o trabalho pesado." },
    { key: "memory", title: "Memória", hint: "Escreve a página de memória de cada entrega.",
      empty: "Vazio: o próprio Zabot anota o que mudou, sem usar um modelo." }
]
/// What still has to be chosen in `team`, in words; empty when it can work.
function missing(team) {
    return roles.filter(r => r.required && !team.some(e => e.role === r.key)).map(r => r.missing).join(" e ")
}

const efforts = { none: "Nenhum", minimal: "Mínimo", low: "Baixo", medium: "Médio", high: "Alto", xhigh: "Muito alto",
                  max: "Máximo", ultra: "Ultra", persistent: "Persistente" }
function effort(id, title) {
    return efforts[id] || title || id
}

/// What `agent` (an item of Dev.agents) offers in the login of a space; null when it was not asked yet.
function offer(agent, space) {
    return agent && agent.offers && agent.offers[space || ""] || null
}
/// The entry of the offer for a model; an empty id is "whatever the agent uses".
function model(agent, space, id) {
    const o = offer(agent, space)
    return o && o.models.find(m => m.id === (id || "")) || null
}
/// How a model of an offer is called on the screen.
function modelName(m) {
    return m.id === "default" ? "Recomendado" : m.title || m.id
}
function modelTitle(agent, space, id) {
    const m = id ? model(agent, space, id) : null
    return m ? modelName(m) : id || ""
}

const roleNames = { orchestrator: "Comando", heavy: "Pesado", implement: "Leve", review: "Revisão", memory: "Memória",
                    test: "Testes", research: "Pesquisa", integrate: "Integração" }

const modes = [
    { key: "project", title: "Na pasta do projeto", hint: "Você vê as mudanças na hora" },
    { key: "temporary", title: "Em uma cópia temporária", hint: "Apagada depois da entrega" },
    { key: "readonly", title: "Só leitura", hint: "Não muda nenhum arquivo" }
]
function modeTitle(key) {
    const m = modes.find(x => x.key === key)
    return m ? m.title : ""
}

const states = {
    idle: { title: "Pronta", tone: "neutral" },
    waiting: { title: "Esperando você", tone: "warn" },
    preparing: { title: "Preparando", tone: "good" },
    working: { title: "Trabalhando", tone: "good" },
    delivering: { title: "Entregando", tone: "good" },
    held: { title: "Falta limpar", tone: "warn" },
    closed: { title: "Encerrada", tone: "neutral" }
}
function state(key) {
    return states[key] || states.idle
}
function busy(key) {
    return key === "preparing" || key === "working" || key === "delivering"
}

const taskStates = { queued: "Na fila", working: "Trabalhando", completed: "Pronta", failed: "Falhou", canceled: "Cancelada",
                     cancelled: "Cancelada", input_required: "Esperando" }
function taskState(t) {
    return t.substatus === "waiting_folder" ? "Esperando pasta" : taskStates[t.status] || t.status
}

function size(bytes) {
    const b = Number(bytes) || 0
    if (b >= 1e9)
        return (b / 1e9).toFixed(1).replace(".", ",") + " GB"
    if (b >= 1e6)
        return Math.round(b / 1e6) + " MB"
    return Math.round(b / 1e3) + " KB"
}

function ago(ms) {
    if (!ms)
        return ""
    const s = (Date.now() - ms) / 1000
    if (s < 60)
        return "agora"
    if (s < 3600)
        return Math.floor(s / 60) + " min"
    if (s < 86400)
        return Math.floor(s / 3600) + " h"
    if (s < 86400 * 30)
        return Math.floor(s / 86400) + " d"
    return new Date(ms).toLocaleDateString()
}

function tokens(count) {
    if (count >= 1e6)
        return (count / 1e6).toFixed(1).replace(".", ",") + " mi"
    return count >= 1000 ? Math.round(count / 1000) + " mil" : String(Math.round(count))
}
