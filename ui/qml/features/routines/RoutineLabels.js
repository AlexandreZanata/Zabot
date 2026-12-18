.pragma library

// Nomes em português dos estados e das políticas de uma rotina. Marcados para tradução no
// contexto "zabot" (DEC-164): quem mostra passa por `qsTranslate("zabot", ...)`.

const states = {
    planned: QT_TRANSLATE_NOOP("zabot", "Na fila"),
    prechecking: QT_TRANSLATE_NOOP("zabot", "Conferindo"),
    starting: QT_TRANSLATE_NOOP("zabot", "Iniciando"),
    running: QT_TRANSLATE_NOOP("zabot", "Rodando"),
    needs_attention: QT_TRANSLATE_NOOP("zabot", "Precisa de você"),
    succeeded: QT_TRANSLATE_NOOP("zabot", "Concluída"),
    quiet: QT_TRANSLATE_NOOP("zabot", "Sem novidade"),
    failed: QT_TRANSLATE_NOOP("zabot", "Falhou"),
    cancelled: QT_TRANSLATE_NOOP("zabot", "Cancelada"),
    expired: QT_TRANSLATE_NOOP("zabot", "Expirou"),
    skipped_missed: QT_TRANSLATE_NOOP("zabot", "Pulada: perdeu a hora"),
    skipped_overlap: QT_TRANSLATE_NOOP("zabot", "Pulada: a anterior ainda rodava"),
    skipped_precheck: QT_TRANSLATE_NOOP("zabot", "Pulada: nada a fazer"),
    skipped_limit: QT_TRANSLATE_NOOP("zabot", "Pulada: limite de uso"),
    skipped_disabled: QT_TRANSLATE_NOOP("zabot", "Pulada: desligada")
}

function state(id) {
    return states[id] !== undefined ? qsTranslate("zabot", states[id]) : id
}

// Tom do `Chip` para um estado.
function tone(id) {
    if (id === "succeeded")
        return "good"
    if (id === "failed" || id === "expired")
        return "bad"
    if (id === "needs_attention" || id === "running" || id === "starting" || id === "prechecking" || id === "planned")
        return "warn"
    return "neutral"
}

const causes = { schedule: QT_TRANSLATE_NOOP("zabot", "agenda"), event: QT_TRANSLATE_NOOP("zabot", "evento"), manual: QT_TRANSLATE_NOOP("zabot", "manual") }

function cause(id) {
    return causes[id] !== undefined ? qsTranslate("zabot", causes[id]) : id
}

const scheduleTypes = [
    { id: "daily", name: QT_TRANSLATE_NOOP("zabot", "Todo dia") },
    { id: "weekdays", name: QT_TRANSLATE_NOOP("zabot", "Dias úteis") },
    { id: "weekly", name: QT_TRANSLATE_NOOP("zabot", "Dias da semana") },
    { id: "monthly", name: QT_TRANSLATE_NOOP("zabot", "Todo mês") },
    { id: "interval", name: QT_TRANSLATE_NOOP("zabot", "De tempos em tempos") },
    { id: "once", name: QT_TRANSLATE_NOOP("zabot", "Uma vez") },
    { id: "manual", name: QT_TRANSLATE_NOOP("zabot", "Só quando eu pedir") },
    { id: "cron", name: QT_TRANSLATE_NOOP("zabot", "Avançado (cron)") }
]

const missed = [
    { id: "run_once", name: QT_TRANSLATE_NOOP("zabot", "Rodar uma vez ao voltar") },
    { id: "skip", name: QT_TRANSLATE_NOOP("zabot", "Pular") }
]

const overlap = [
    { id: "skip", name: QT_TRANSLATE_NOOP("zabot", "Pular a nova") },
    { id: "queue", name: QT_TRANSLATE_NOOP("zabot", "Esperar e rodar em seguida") },
    { id: "coalesce", name: QT_TRANSLATE_NOOP("zabot", "Juntar numa só") }
]

const onLimit = [
    { id: "skip", name: QT_TRANSLATE_NOOP("zabot", "Pular") },
    { id: "wait", name: QT_TRANSLATE_NOOP("zabot", "Esperar o limite voltar") }
]

const weekdays = [
    { day: 1, name: QT_TRANSLATE_NOOP("zabot", "Seg") }, { day: 2, name: QT_TRANSLATE_NOOP("zabot", "Ter") }, { day: 3, name: QT_TRANSLATE_NOOP("zabot", "Qua") }, { day: 4, name: QT_TRANSLATE_NOOP("zabot", "Qui") },
    { day: 5, name: QT_TRANSLATE_NOOP("zabot", "Sex") }, { day: 6, name: QT_TRANSLATE_NOOP("zabot", "Sáb") }, { day: 0, name: QT_TRANSLATE_NOOP("zabot", "Dom") }
]
