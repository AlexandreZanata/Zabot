.pragma library

// Nomes em português para o que o agente anuncia em inglês.

const efforts = {
    "default": QT_TRANSLATE_NOOP("zabot", "Padrão"),
    "none": QT_TRANSLATE_NOOP("zabot", "Nenhum"),
    "minimal": QT_TRANSLATE_NOOP("zabot", "Mínimo"),
    "low": QT_TRANSLATE_NOOP("zabot", "Baixo"),
    "medium": QT_TRANSLATE_NOOP("zabot", "Médio"),
    "high": QT_TRANSLATE_NOOP("zabot", "Alto"),
    "xhigh": QT_TRANSLATE_NOOP("zabot", "Muito alto"),
    "max": QT_TRANSLATE_NOOP("zabot", "Máximo")
}

// Rótulo do nível de esforço `id`; `name` é o nome que o agente deu.
function effort(id, name) {
    const known = efforts[id]
    return known !== undefined ? qsTranslate("zabot", known) : (name || id)
}

// Nome de uma opção `id` entre `values` ([{id, name}]); vazio se não está na lista.
function nameOf(values, id) {
    for (let i = 0; i < values.length; ++i) {
        if (values[i].id === id)
            return qsTranslate("zabot", values[i].name)
    }
    return ""
}

// Letra da opção `index` de um cartão: A, B, C...
function letter(index) {
    return String.fromCharCode(65 + index)
}
