#include "Translator.h"

#include <atomic>

namespace zabot::i18n {

namespace {

struct Entry {
    const char *key;
    const char *pt;
    const char *en;
};

constexpr Entry kCatalog[] = {
    // CLI general
    { "cli.invalid_lang", "Idioma inválido: %1 (use pt ou en).", "Invalid language: %1 (use pt or en)." },
    { "cli.usage_hint", "Argumentos inválidos. Use `zabotctl --help`.", "Invalid arguments. Run `zabotctl --help`." },
    { "cli.missing_arg", "Argumento obrigatório ausente: %1.", "Missing required argument: %1." },
    { "cli.unknown_subcmd", "Subcomando desconhecido: %1.", "Unknown subcommand: %1." },
    { "cli.data_dir_err", "Diretório de dados inválido: %1", "Invalid data directory: %1" },

    // Audit
    { "audit.ok", "Auditoria íntegra: %1 evento(s) verificado(s).", "Audit intact: %1 event(s) verified." },
    { "audit.chain_ok", "Cadeia de auditoria íntegra: %1 evento(s) (último hash %2).", "Audit chain intact: %1 event(s) (last hash %2)." },
    { "audit.chain_broken", "FALHA DE AUDITORIA no seq %1: esperado %2, obtido %3.", "AUDIT FAILURE at seq %1: expected %2, got %3." },
    { "audit.tampered", "FALHA DE AUDITORIA no seq %1: %2", "AUDIT FAILURE at seq %1: %2" },
    { "audit.invalid_days", "O período de retenção (--days) deve ser maior que zero.", "Retention period (--days) must be greater than zero." },
    { "audit.journald_unavailable", "Exportação para journald indisponível (compilado sem libsystemd).", "Journald export unavailable (built without libsystemd)." },
    { "audit.exported", "Exportados %1 evento(s) no formato %2.", "Exported %1 event(s) in %2 format." },
    { "audit.purged", "Purga concluída: %1 snapshot(s), %2 métrica(s), %3 evento(s) e %4 blob(s) removidos.",
      "Purge complete: %1 snapshot(s), %2 metric(s), %3 event(s), and %4 blob(s) removed." },

    // Store, backup & legacy import
    { "store.not_open", "O banco SQLite não está aberto.", "SQLite database is not open." },
    { "store.backup_ok", "Backup criado em %1.", "Backup created at %1." },
    { "store.backup_fail", "Falha ao criar backup: %1", "Failed to create backup: %1" },
    { "store.restore_ok", "Banco restaurado em %1.", "Database restored to %1." },
    { "store.restore_fail", "Falha ao restaurar backup: %1", "Failed to restore backup: %1" },
    { "store.open_fail", "Falha ao abrir banco SQLite %1: %2", "Failed to open SQLite database %1: %2" },
    { "store.migrate_fail", "Falha na migração %1 v%2: %3", "Migration %1 v%2 failed: %3" },
    { "store.nfs_exclusive", "Sistema de arquivos de rede detectado; usando locking_mode=EXCLUSIVE.",
      "Network filesystem detected; enabling locking_mode=EXCLUSIVE." },
    { "import.dir_missing", "Diretório legado não encontrado: %1.", "Legacy directory not found: %1." },
    { "import.missing", "Banco legado não encontrado em %1.", "Legacy database not found at %1." },
    { "import.open_ro_fail", "Falha ao abrir banco legado em modo somente leitura (%1): %2",
      "Failed to open legacy database read-only (%1): %2" },
    { "import.legacy_running_warning", "Aviso: o zabot 0.6.x parece estar em execução; a importação segue em modo somente leitura.",
      "Warning: zabot 0.6.x appears to be running; continuing in read-only mode." },
    { "import.app_running", "Aviso: o zabot 0.6.x parece estar em execução; a importação continua em modo somente leitura.",
      "Warning: zabot 0.6.x appears to be running; continuing in read-only mode." },
    { "import.done", "Importação concluída: %1 tópico(s), %2 mensagem(ns), %3 execução(ões), %4 blob(s), %5 ignorado(s).",
      "Import complete: %1 topic(s), %2 message(s), %3 run(s), %4 blob(s), %5 skipped." },
    { "import.ok", "Importação somente leitura concluída de %1: %2 linha(s) importada(s), %3 blob(s) copiado(s).",
      "Read-only import complete from %1: %2 row(s) imported, %3 blob(s) copied." },

    // Policy
    { "policy.decision_rule", "Decisão %1 pela regra %2 (camada %3).", "Decision %1 by rule %2 (layer %3)." },
    { "policy.default_ask", "Ação %1 requer aprovação por padrão.", "Action %1 requires approval by default." },
    { "policy.default_allow", "Ação %1 permitida por padrão.", "Action %1 allowed by default." },
    { "policy.action_required", "O campo action é obrigatório na regra de política.", "The action field is required for a policy rule." },
    { "policy.locked_by_managed", "A ação %1 está travada pela política gerenciada.", "Action %1 is locked by managed policy." },
    { "policy.cannot_remove_managed", "A regra gerenciada %1 não pode ser removida em tempo de execução.",
      "Managed rule %1 cannot be removed at runtime." },
    { "policy.rule_added", "Regra de política adicionada para %1.", "Policy rule added for %1." },
    { "policy.rule_removed", "Regra de política removida: %1.", "Policy rule removed: %1." },
    { "policy.allow", "Permitido pela regra %1 (%2).", "Allowed by rule %1 (%2)." },
    { "policy.deny", "Negado pela regra %1 (%2).", "Denied by rule %1 (%2)." },
    { "policy.ask", "Requer aprovação (%1).", "Requires approval (%1)." },
    { "policy.locked", "Travado pela política gerenciada (%1).", "Locked by managed policy (%1)." },
    { "policy.tool_changed", "Definição da ferramenta MCP %1/%2 mudou (hash divergente); nova aprovação exigida.",
      "MCP tool definition %1/%2 changed (hash mismatch); re-approval required." },
    { "policy.tool_ok", "Hash da ferramenta MCP %1/%2 validado.", "MCP tool %1/%2 hash verified." },

    // Connector gate (ADR-0021): refusals are read by the agent, the rest by the owner.
    { "gate.unknown_tool", "Ferramenta de app desconhecida: %1. Nada foi feito.", "Unknown app tool: %1. Nothing was done." },
    { "gate.blocked", "\"%1\" está bloqueada neste app. Nada foi feito; não tente por outro caminho.",
      "\"%1\" is blocked for this app. Nothing was done; do not try another way." },
    { "gate.read_only", "O dono liberou este app só para leitura, e \"%1\" muda algo nele. Nada foi feito. Diga ao dono que ele pode liberar a escrita na página do app, na Loja.",
      "The owner gave this app read-only access, and \"%1\" changes something in it. Nothing was done. Tell the owner they can allow writing on the app's page, in the Store." },
    { "gate.read_only_unknown", "O dono liberou este app só para leitura, e o zabot não sabe se \"%1\" muda algo nele. Nada foi feito.",
      "The owner gave this app read-only access, and zabot does not know whether \"%1\" changes something in it. Nothing was done." },
    { "gate.never_ask", "\"%1\" precisa da confirmação do dono, e este agente está configurado para negar sem perguntar. Nada foi feito.",
      "\"%1\" needs the owner's confirmation, and this agent is set to refuse without asking. Nothing was done." },
    { "gate.no_owner", "\"%1\" precisa da confirmação do dono, e não há como perguntar agora. Nada foi feito.",
      "\"%1\" needs the owner's confirmation, and there is no way to ask now. Nothing was done." },
    { "gate.duplicate", "Já há um pedido igual de \"%1\" esperando o dono. Não repita: termine o turno.",
      "An identical request for \"%1\" is already waiting for the owner. Do not repeat it: end the turn." },
    { "gate.waiting", "\"%1\" espera a confirmação do dono. Nada foi feito ainda. Não chame de novo: diga ao dono que falta confirmar e termine o turno; o resultado chega numa mensagem nova.",
      "\"%1\" is waiting for the owner's confirmation. Nothing was done yet. Do not call it again: tell the owner the confirmation is pending and end the turn; the result arrives in a new message." },
    { "gate.refused", "O dono negou \"%1\". Nada foi feito; não tente por outro caminho.",
      "The owner refused \"%1\". Nothing was done; do not try another way." },
    { "gate.expired", "O prazo para o dono confirmar \"%1\" venceu. Nada foi feito.",
      "The time for the owner to confirm \"%1\" ran out. Nothing was done." },
    { "gate.maybe_done", "%1\nA ação pode ter sido feita mesmo assim: confira no app antes de repetir.",
      "%1\nThe action may have been done anyway: check the app before repeating it." },
    { "gate.delivery", "[%1: resposta do dono ao seu pedido]\n%2", "[%1: the owner's answer to your request]\n%2" },
    { "gate.detail_always", "%1 · pede confirmação toda vez", "%1 · asks for confirmation every time" },
    { "gate.detail_ask", "%1 · muda algo no app", "%1 · changes something in the app" },
    { "gate.detail_unknown", "%1 · o zabot não sabe se esta ferramenta muda algo no app",
      "%1 · zabot does not know whether this tool changes something in the app" },
    { "gate.tag_asks", " [pede confirmação do dono]", " [asks for the owner's confirmation]" },
    { "gate.tag_denied", " [indisponível para este agente]", " [not available to this agent]" },

    // Secrets
    { "secret.saved", "Segredo \"%1\" salvo no cofre (%2).", "Secret \"%1\" saved in vault (%2)." },
    { "secret.stored", "Segredo \"%1\" salvo no cofre (%2).", "Secret \"%1\" stored in vault (%2)." },
    { "secret.deleted", "Segredo \"%1\" removido do cofre.", "Secret \"%1\" removed from vault." },
    { "secret.not_found", "Segredo \"%1\" não encontrado.", "Secret \"%1\" not found." },
    { "secret.backend_unavail", "Nenhum cofre seguro disponível (defina ZABOT_ALLOW_PLAINTEXT_VAULT=1 para fallback 0600 explícito).",
      "No secure vault backend available (set ZABOT_ALLOW_PLAINTEXT_VAULT=1 for explicit 0600 fallback)." },
    { "secret.migrated", "Migrados %1 segredo(s) para o cofre (%2).",
      "Migrated %1 secret(s) to vault (%2)." },

    // Sandbox
    { "sandbox.ok", "Sandbox ativo: no_new_privs=%1, landlock_abi=%2, seccomp=%3.",
      "Sandbox active: no_new_privs=%1, landlock_abi=%2, seccomp=%3." },
    { "sandbox.deny_fs", "Escrita fora do worktree negada pelo kernel.", "Write outside worktree denied by kernel." },
    { "sandbox.deny_syscall", "Syscall bloqueada pelo seccomp.", "Syscall blocked by seccomp." },
    { "sandbox.proxy_denied", "Host fora da allowlist bloqueado pelo proxy: %1.",
      "Host outside allowlist blocked by proxy: %1." },
    { "sandbox.self_test_fail", "Falha ao executar autoteste do zabot-sandbox.", "Failed to run zabot-sandbox self-test." },

    // ACP mediated terminal/fs
    { "acp.fs_denied", "Acesso negado pela política (%1): %2", "Access denied by policy (%1): %2" },
    { "acp.fs_policy_denied", "Acesso %1 negado para %2: %3", "Access %1 denied for %2: %3" },
    { "acp.exec_denied", "Execução negada para %1: %2", "Execution denied for %1: %2" },
    { "acp.exec_needs_approval", "Execução de %1 requer aprovação: %2", "Execution of %1 requires approval: %2" },
    { "acp.method_unsupported", "Método não suportado: %1", "Unsupported method: %1" },
    { "acp.term_cmd_required", "O comando do terminal é obrigatório.", "Terminal command is required." },
    { "acp.term_limit", "Limite de terminais simultâneos atingido.", "Concurrent terminal limit reached." },
    { "acp.term_unknown", "Terminal desconhecido: %1", "Unknown terminal: %1" },

    // Daemon & RPC
    { "daemon.started", "zabotd ativo em %1.", "zabotd listening on %1." },
    { "daemon.lock_busy", "Outro zabotd já detém o lock %1.", "Another zabotd already holds lock %1." },
    { "daemon.disconnected", "Conexão com zabotd encerrada.", "Connection to zabotd closed." },
    { "daemon.unreachable", "Não foi possível conectar ao zabotd em %1: %2", "Unable to connect to zabotd at %1: %2" },
    { "daemon.already_running", "Outro zabotd já está em execução (%1).", "Another zabotd is already running (%1)." },
    { "daemon.draining", "zabotd em draining para atualização; novos turnos bloqueados.",
      "zabotd draining for update; new turns paused." },
    { "daemon.resumed", "zabotd retomado; novos turnos aceitos.", "zabotd resumed; accepting new turns." },
    { "daemon.stopping", "Encerrando zabotd (%1).", "Stopping zabotd (%1)." },
    { "daemon.peer_denied", "Conexão recusada: UID diferente do daemon.", "Connection rejected: client UID mismatch." },
    { "daemon.version_mismatch", "Versão de protocolo incompatível (cliente %1, servidor %2).",
      "Incompatible protocol version (client %1, server %2)." },
    { "daemon.proto_mismatch", "Versão de protocolo incompatível (cliente %1, servidor %2).",
      "Incompatible protocol version (client %1, server %2)." },
    { "daemon.overloaded", "Fila de saída do cliente excedeu o limite; reconecte a partir do último seq.",
      "Client output queue exceeded limit; reconnect from last seq." },
    { "daemon.rollback", "Falhas consecutivas de inicialização detectadas (%1); rollback sinalizado em update-rollback.json.",
      "Consecutive startup failures detected (%1); rollback flagged in update-rollback.json." },

    // Benchmark catalog & Auto router (ADR-0017)
    { "router.no_candidate", "Nenhum modelo elegível na allowlist para o papel %1.",
      "No eligible model in allowlist for role %1." },
    { "router.selected_reason", "Selecionado %1 (perfil %2, papel %3): Q_eff=%4, custo_eff=%5, economia est.=%6%.",
      "Selected %1 (profile %2, role %3): Q_eff=%4, eff_cost=%5, est. savings=%6%." },
    { "router.no_escalation", "Nenhum modelo mais forte elegível para escalonar %1 no papel %2.",
      "No stronger eligible model available to escalate %1 for role %2." },
    { "router.escalated_reason", "Escalonado de %1 (Q=%3) para %2 (Q=%4) após falha na verificação.",
      "Escalated from %1 (Q=%3) to %2 (Q=%4) after verification failure." },
    { "catalog.not_found", "Catálogo de modelos não encontrado: %1.",
      "Model catalog not found: %1." },
    { "catalog.model_not_found", "Modelo não encontrado no catálogo: %1.",
      "Model not found in catalog: %1." },
    { "catalog.synced", "Catálogo salvo em %1 (%2 modelo(s), %3 fonte(s)).",
      "Catalog saved to %1 (%2 model(s), %3 source(s))." },
    { "catalog.curl_missing", "Utilitário curl não encontrado para sincronização HTTP.",
      "curl utility not found for HTTP sync." },
    { "catalog.aa_key_missing", "Variável de ambiente %1 não definida para a API da Artificial Analysis.",
      "Environment variable %1 is not set for the Artificial Analysis API." },
    { "catalog.fetch_fail", "Falha ao baixar dados de %1: %2",
      "Failed to fetch data from %1: %2" },
    { "catalog.probed_efforts", "Sondados %1 modelo(s) e atualizado %2.",
      "Probed %1 model(s) and updated %2." },
    { "router.calibrated", "Calibração concluída de %1: %2 decisão(ões) e %3 resultado(s) de tarefa gravados.",
      "Calibration complete from %1: %2 decision(s) and %3 task outcome(s) recorded." },
    { "router.savings_summary", "Decisões: %1 | Escalonamentos: %2 | Economia média estimada: %3%.",
      "Decisions: %1 | Escalations: %2 | Avg estimated savings: %3%." },
    { "router.quota_updated", "Cota atualizada para %1: folga=%2%.",
      "Quota updated for %1: headroom=%2%." },

    // Hub mediation (ADR-0020)
    { "hub.scope_denied", "Ferramenta \"%1\" não permitida para o papel \"%2\".",
      "Tool \"%1\" is not allowed for role \"%2\"." },
    { "hub.policy_denied", "Chamada da ferramenta \"%1\" negada pela política.",
      "Call to tool \"%1\" denied by policy." },

    // Catalog sync, signing & drift alerts (ADR-0020)
    { "catalog.cache_fresh", "Cache do catálogo ainda válido (%1); pulando download.",
      "Catalog cache is still fresh (%1); skipping download." },
    { "catalog.missing_alert", "Alerta: modelo(s) ausente(s) no CLI local: %1.",
      "Alert: model(s) missing from local CLI: %1." },
    { "catalog.signed_ok", "Catálogo assinado com Ed25519: %1.",
      "Catalog signed with Ed25519: %1." },
    { "catalog.verify_ok", "Assinatura Ed25519 do catálogo válida: %1.",
      "Catalog Ed25519 signature valid: %1." },
    { "catalog.verify_fail", "FALHA na verificação da assinatura do catálogo: %1.",
      "Catalog signature verification FAILED: %1." },
    { "catalog.crypto_unavail", "Biblioteca OpenSSL libcrypto não disponível neste build.",
      "OpenSSL libcrypto library is not available in this build." },
    { "catalog.key_generated", "Par de chaves Ed25519 gerado em %1 e %2.",
      "Ed25519 keypair generated at %1 and %2." },

    // SCM (ADR-0020)
    { "scm.gh_missing", "CLI `gh` não encontrado no PATH.",
      "`gh` CLI not found on PATH." },
    { "scm.policy_blocked", "Operação SCM \"%1\" bloqueada pela política: %2.",
      "SCM operation \"%1\" blocked by policy: %2." },
    { "scm.failed", "Falha no comando SCM (%1): %2.",
      "SCM command failed (%1): %2." },

    // SSH remote daemon tunnel (ADR-0020)
    { "ssh.missing", "Binário `ssh` não encontrado no PATH.",
      "`ssh` binary not found on PATH." },
    { "ssh.tunnel_failed", "Falha no túnel SSH para %1: %2.",
      "SSH tunnel to %1 failed: %2." },
    { "ssh.tunnel_ready", "Túnel SSH ativo: %1 -> %2.",
      "SSH tunnel active: %1 -> %2." },

    // RSI dynamic orchestration & model pool (ADR-0027)
    { "rsi.baseline_measured", "Baseline medida em %1: %2 (alvo: %3).",
      "Baseline measured at %1: %2 (target: %3)." },
    { "rsi.candidate_kept", "Candidata %1 aceita (%2): métrica %3 -> %4.",
      "Candidate %1 kept (%2): metric %3 -> %4." },
    { "rsi.candidate_discarded", "Candidata %1 descartada: métrica %2 (melhor atual: %3).",
      "Candidate %1 discarded: metric %2 (current best: %3)." },
    { "rsi.wave_finished", "Onda RSI %1 concluída (melhor=%2, sem_melhora=%3, aceitas=%4, descartadas=%5).",
      "RSI wave %1 finished (best=%2, stalled=%3, kept=%4, discarded=%5)." },
    { "rsi.stalled", "Aviso RSI: %1 ondas sem melhora; renovando sessão e escalando estratégia.",
      "RSI warning: %1 waves without improvement; renewing session and escalating strategy." },
    { "rsi.pool_empty", "Pool de modelos vazia; informe --pool ou \"pool\" na configuração.",
      "Model pool is empty; specify --pool or \"pool\" in configuration." },
};

std::atomic<int> g_lang{ -1 };

Lang parseEnvCode(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s.startsWith(QLatin1String("en")))
        return Lang::En;
    return Lang::Pt;
}

const Entry *findEntry(const char *key)
{
    if (!key)
        return nullptr;
    for (const Entry &e : kCatalog) {
        if (qstrcmp(e.key, key) == 0)
            return &e;
    }
    return nullptr;
}

QString formatArgs(QString msg, const QStringList &args)
{
    for (int i = 0; i < args.size(); ++i)
        msg.replace(QLatin1Char('%') + QString::number(i + 1), args.at(i));
    return msg;
}

} // namespace

Lang Translator::detectFromEnvironment()
{
    const QString zl = qEnvironmentVariable("ZABOT_LANG");
    if (!zl.isEmpty())
        return parseEnvCode(zl);
    const QString lc = qEnvironmentVariable("LC_ALL");
    if (!lc.isEmpty())
        return parseEnvCode(lc);
    return parseEnvCode(qEnvironmentVariable("LANG"));
}

Lang Translator::current()
{
    const int v = g_lang.load(std::memory_order_relaxed);
    if (v == int(Lang::Pt) || v == int(Lang::En))
        return Lang(v);
    const Lang det = detectFromEnvironment();
    g_lang.store(int(det), std::memory_order_relaxed);
    return det;
}

QString Translator::currentCode()
{
    return current() == Lang::En ? QStringLiteral("en") : QStringLiteral("pt");
}

void Translator::setLanguage(Lang lang)
{
    g_lang.store(int(lang), std::memory_order_relaxed);
}

bool Translator::setLanguageCode(const QString &code)
{
    const QString s = code.trimmed().toLower();
    if (s == QLatin1String("pt") || s == QLatin1String("pt-br") || s == QLatin1String("pt_br")) {
        setLanguage(Lang::Pt);
        return true;
    }
    if (s == QLatin1String("en") || s == QLatin1String("en-us") || s == QLatin1String("en_us")) {
        setLanguage(Lang::En);
        return true;
    }
    return false;
}

QString Translator::tr(const char *key, const QStringList &args)
{
    return trFor(current(), key, args);
}

QString Translator::trFor(Lang lang, const char *key, const QStringList &args)
{
    const Entry *e = findEntry(key);
    if (!e)
        return formatArgs(QString::fromUtf8(key ? key : ""), args);
    return formatArgs(QString::fromUtf8(lang == Lang::En ? e->en : e->pt), args);
}

QStringList Translator::allKeys()
{
    QStringList out;
    for (const Entry &e : kCatalog)
        out << QString::fromLatin1(e.key);
    return out;
}

} // namespace zabot::i18n
