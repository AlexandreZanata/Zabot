.pragma library

// Textos do uso dos provedores (DEC-228), a partir dos mapas de `Usage`.

/// O que mostrar no lugar do número quando não há valor.
function stateText(state) {
    switch (state) {
    case "disabled":
        return "Consulta desligada"
    case "pending":
        return "Lendo…"
    case "signed_out":
        return "Sem login"
    default:
        return "Uso indisponível"
    }
}

/// "Claude · Max 5x" ou só o nome.
function title(name, plan) {
    return plan && plan !== "" ? name + " · " + plan : name
}

/// "redefinição em 4 h 13 min", vazio sem data.
function resetText(resetIn) {
    return resetIn && resetIn !== "" ? "redefinição em " + resetIn : ""
}

/// "Organização · Plano", só com o que existe.
function identity(organization, plan) {
    const parts = []
    if (organization && organization !== "")
        parts.push(organization)
    if (plan && plan !== "")
        parts.push(plan)
    return parts.join(" · ")
}

/// Faixa da cor: 2 perto do limite, 1 em atenção, 0 normal.
function level(percent) {
    if (percent >= 90)
        return 2
    if (percent >= 75)
        return 1
    return 0
}

/// A conta mostrada pelo provedor: a ativa ou a primeira.
function activeAccount(provider) {
    const list = provider && provider.accounts ? provider.accounts : []
    for (let i = 0; i < list.length; ++i) {
        if (list[i].active)
            return list[i]
    }
    return list.length > 0 ? list[0] : null
}
