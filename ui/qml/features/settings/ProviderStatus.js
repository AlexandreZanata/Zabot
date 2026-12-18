.pragma library

// O estado de um provedor na lista e no detalhe (DEC-235), a partir de `Bots.agents[i]` e de
// `Setup.status(id)`.

/// "Conectado", "Não baixado"... em uma palavra, para a pílula do detalhe.
function pill(info, status) {
    if (!info.installed)
        return status && status.installable ? "Não baixado" : "Não instalado"
    if (status && status.outdated)
        return "Atualização necessária"
    if (!info.trusted)
        return "Aguarda confiança"
    return "Conectado"
}

/// A linha de baixo da lista: o email da conta, ou o que falta.
function text(info, status, email) {
    if (!info.installed)
        return pill(info, status)
    if (!info.trusted)
        return "Aguarda confiança"
    if (email && email !== "")
        return email
    return "Disponível neste computador"
}

/// Tom da pílula (`Chip.tone`).
function tone(info, status) {
    const p = pill(info, status)
    return p === "Conectado" ? "good" : p === "Não baixado" || p === "Não instalado" ? "neutral" : "warn"
}
