---
id: arq-visao-geral
titulo: Visão geral da arquitetura-alvo
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0001, ADR-0004, ADR-0005, ADR-0006, ADR-0009]
---

# Visão geral

O Zabot passa de um app monolítico para **um núcleo por usuário (`zabotd`) e clientes finos**. O núcleo coordena **agentes nativos via ACP**, cada tarefa no próprio worktree e na própria sandbox. A UI Qt/QML (os 140 QML originais) vira um cliente que lê de um cache local e conversa com o núcleo por JSON-RPC sobre socket Unix.

**Referência:** o cliente novo do OpenCode, que separa servidor headless e clientes finos assinando um stream de eventos, usa sessões em árvore para subagentes, permissões allow/ask/deny por padrão e snapshots git por turno. **Diferenças:** nosso núcleo não roda loop de LLM (INV-01): orquestra agentes de vários fornecedores. E o cliente é QML nativo, não web.

## Processos e canais

```mermaid
flowchart TB
  subgraph GUI["Sessão gráfica (Wayland/X11)"]
    UI["zabot — UI Qt Quick<br/>140 QML · ViewModels-proxy · ClientStore"]
    WE["QtWebEngineProcess<br/>navegador/PDF"]
  end
  subgraph EXT["Clientes externos"]
    CTL["zabotctl (CLI)"]
    ED["Editores via ACP<br/>(zabotctl acp)"]
  end
  subgraph SVC["systemd --user · zabot.slice"]
    subgraph D["zabotd"]
      ORQ["Orchestrator<br/>Scheduler · ResumeManager"]
      RT["AgentRouter<br/>rodízio"]
      POOL["AgentPool<br/>sessões quentes"]
      BUS["AgentBus<br/>push agente↔agente"]
      HUB["HubServer<br/>gateway MCP"]
      POL["PolicyEngine"]
      ST["StoreWriter<br/>EventLog"]
    end
    subgraph T1["escopo systemd por tarefa (zabot-tasks.slice)"]
      SB["zabot-sandbox<br/>bwrap + Landlock + seccomp"]
      AG["agente nativo ACP<br/>Claude Code · Codex · Gemini · OpenCode…"]
    end
    HB["zabot-hub-bridge<br/>(fallback MCP stdio)"]
    PX["proxy de saída<br/>allowlist"]
    SC["sidecars Go<br/>WhatsApp · Telegram · Discord"]
  end
  DB[("zabot.db<br/>SQLite WAL")]
  BL[("blobs/ sha256")]
  WT[("worktrees git")]
  OS["D-Bus: Notifications · Secret Service<br/>systemd1 · login1 · portais"]
  NET["APIs dos fornecedores · MCP remotos · GitHub/GitLab"]

  UI <-->|"JSON-RPC 2.0 / UDS core.sock"| D
  CTL <-->|"JSON-RPC / UDS"| D
  ED <-->|"ACP stdio"| CTL
  UI --- WE
  POOL -->|"StartTransientUnit"| SB --> AG
  POOL <-->|"ACP stdio + MCP-over-ACP"| AG
  AG -.->|"MCP stdio (fallback)"| HB -.->|"UDS hub.sock + token"| HUB
  AG -->|"HTTPS"| PX --> NET
  D <-->|"JSON por linha"| SC
  ST --> DB
  ST --> BL
  ORQ -->|"git worktree/checkpoint/merge"| WT
  AG -->|"rw só no próprio worktree"| WT
  D <--> OS
  UI <--> OS
  HUB -.->|"pedidos browser_* à UI provedora"| UI
```

## Quem fala com quem

| De → Para | Protocolo | Notas |
|---|---|---|
| UI, `zabotctl` ↔ `zabotd` | JSON-RPC 2.0 NDJSON sobre `$XDG_RUNTIME_DIR/zabot-orq/core.sock` ([core-rpc](../protocolo/core-rpc.md)) | `SO_PEERCRED` (mesmo uid), handshake `core/hello`, eventos com `seq` |
| `zabotd` ↔ agente | ACP v1 em stdio | `AcpClient` atual, mais `terminal/*` e `fs/*` mediados |
| Agente → ferramentas do hub | MCP-over-ACP (preferido) ou `zabot-hub-bridge` → `hub.sock` | Token e escopo por principal (`id_principals`) |
| `zabotd` → conectores MCP | HTTP/stdio, conexões persistentes | Gateway MCP (ADR-0009): o agente só vê o servidor `hub` |
| `zabotd` ↔ sidecars | JSON por linha `{id, op, args}` | Protocolo atual, sem mudança |
| `zabotd` → SO | D-Bus | `systemd1` (escopos), `login1` (inibir suspensão), `Notifications`, Secret Service |
| UI → SO | D-Bus/portais | FileChooser, OpenURI, área de transferência (só a UI) |
| `zabotd` → UI | Requisição reversa no mesmo socket | Ferramentas `browser_*`; a UI se registra como provedora `browser` |
| Dados grandes | Referência `sha256` | A UI lê `blobs/` direto (mesmo uid); nada de bytes grandes no socket |

## Do monólito ao zabotd (ADR-0001)

| Passo | Fase | O que muda |
|---|---|---|
| 1 | F0 | `libzabotcore` sem QtGui; interface `CoreApi` assíncrona (comandos + eventos); ViewModels falam só com `CoreApi` + `ClientStore`; implementação `InProcessCore` |
| 2 | F1 | Orquestrador, pool, barramento, roteador, políticas e sandbox nascem **atrás** de `CoreApi` |
| 3 | F2 | `zabotd` = `libzabotcore` + `RpcServer`; a UI usa `RemoteCore`; `ZABOT_INPROC=1` mantém o modo em processo para testes; `flock` em `core.lock` garante um núcleo por usuário |

**Fica na UI:** `App`, `Ui`, `Avatars`, `Markdown`, `Actions`, `Attention` (derivado), `Browsers` (WebEngine) e a área de transferência. O resto vira proxy (veja [UI e contratos QML](ui-e-contratos-qml.md)).

## Leia a seguir

- [Agentes nativos e rotatividade](agentes-nativos-e-rotatividade.md): como a interação entre agentes fica em milissegundos.
- [Orquestrador](orquestrador.md): runs, tarefas, worktrees e integração.
- [Segurança](seguranca.md) e [Persistência](persistencia.md).
