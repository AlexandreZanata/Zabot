---
id: arq-seguranca
titulo: Segurança enterprise
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0003, ADR-0009, INV-07, INV-08, INV-09]
---

# Segurança

Premissa: **a permissão ACP é cooperativa**. O agente pode estar em modo "aprovar tudo" ou usar ferramentas internas que não pedem nada. Por isso a fronteira é o kernel (INV-08).

## 1. Camadas

| Camada | Garante | O agente contorna? | Fase |
|---|---|---|---|
| Políticas + aprovação ACP | Intenção, UX, registro | **Sim** | F1 |
| Mediação (`fs/*`, `terminal/*`, ferramentas do hub) | Caminho, comando e ferramenta checados no `zabotd` | Só com ferramentas próprias; aí as camadas de baixo seguram | F1 |
| Sandbox: bwrap (namespaces de mount/pid/ipc/uts), Landlock, seccomp, `no_new_privs`, `--new-session` | O que é visível e gravável; syscalls | Não (kernel) | F1 (Landlock), F2 (bwrap) |
| Rede: netns + proxy com allowlist | Hosts acessíveis | Não; o que ignora o proxy falha fechado | F2 |
| cgroup (escopo systemd por tarefa) | CPU, memória, PIDs; morte da árvore inteira | Não | F1 |
| Identidade: token por principal, `depth ≤ 3`, revogação no fim | Escopo das ferramentas do hub | Não | F1 |

## 2. Perfil de sandbox por tarefa (`zabot-sandbox`)

| Recurso | Acesso |
|---|---|
| `/usr`, `/lib*`, runtimes de agentes | Somente leitura |
| `/etc` | Seletivo: certificados, `resolv.conf`, `passwd`/`group`, `localtime` |
| Worktree da tarefa | Leitura e escrita |
| `.git` comum do repositório | Leitura e escrita (objetos e refs são necessários), com `config` e `hooks` remontados **somente leitura** por cima. O `zabotd` rejeita refs alteradas fora de `refs/heads/zabot/*` e `refs/zabot/*` |
| Diretório da conta do agente (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`…) | Leitura e escrita, só a conta da tarefa |
| Caches de toolchain (`~/.cache/pnpm`, `~/.cargo/registry`, `~/.m2`…) | Leitura e escrita, por política |
| `~/.gitconfig` | Somente leitura |
| `~/.ssh`, `~/.gnupg`, outros repositórios, diretório de dados do Zabot | **Invisíveis** |
| `/tmp` | tmpfs privado |
| Rede | `aberta` (padrão no MVP), `restrita` (netns + proxy) ou `offline` |

- **Rede restrita:** proxy HTTP CONNECT do `zabotd` num socket Unix montado na sandbox, com repasse local `127.0.0.1:3128` dentro do netns e `HTTPS_PROXY` no ambiente. O que ignora o proxy falha fechado. O Landlock ABI ≥ 4 restringe portas TCP, não hosts; daí o proxy.
- **Pegadinhas:**
  - o Ubuntu 24.04+ restringe namespaces de usuário sem privilégio, então o pacote instala um perfil AppArmor com `userns` para o `zabot-sandbox`;
  - sandboxes próprias dos agentes (Claude Code usa bubblewrap; Codex usa Landlock/seccomp) podem falhar aninhadas. Com a sandbox do Zabot ativa, desligue a do agente ou permita userns aninhado, validando na matriz de testes.

## 3. Motor de políticas (`PolicyEngine`)

**Ações:**
- `fs.read`, `fs.write` (glob de caminho)
- `exec` (padrão de comando, ex.: `git *`, `rm -rf *`)
- `net.connect` (host)
- `mcp.call:<servidor>/<ferramenta>`
- `git.push`, `git.merge`, `pr.create`, `pr.merge` (negada por padrão)
- `secret.use:<nome>`, `channel.send:<plataforma>`, `browser.navigate`

**Precedência (no mesmo nível, `deny` vence):**
1. Política gerenciada `/etc/zabot-orq/policy.d/*.toml`, do administrador, com `[locks]` que o usuário não sobrescreve.
2. Projeto: `.zabot/policy.toml`, revisado no repositório.
3. Agente: `bot.permissions` (contrato existente na `PermissionsPage`).
4. Sessão: respostas dadas durante o run.

**Respostas ACP → regras:**

| Opção ACP | Efeito |
|---|---|
| `allow_once` | Nenhuma regra; registra `po_approvals` |
| `allow_always` | Regra `allow` com escopo `workspace` (projeto). `always` global só se o usuário escolher explicitamente |
| `reject_once` | Nega este pedido |
| `reject_always` | Regra `deny` |

- **Fixação de ferramentas:** se a definição de uma ferramenta MCP mudar (hash ≠ `po_tool_definitions.approved_sha256`), ela exige nova aprovação.
- **Aprovação remota** (WhatsApp/Telegram/Discord): por padrão só ações de baixo risco; `git.push`, `pr.merge` e `secret.use` exigem o app.

Exemplo de política gerenciada:

```toml
# /etc/zabot-orq/policy.d/10-empresa.toml
[[rule]]
effect = "deny"
action = "net.connect"
target = "*"
except = ["api.anthropic.com", "*.openai.com", "github.com", "*.github.com"]

[[rule]]
effect = "ask"
action = "git.push"
target = "refs/heads/main"

[locks]
"sandbox.rede"  = "restrita"
"telemetria"    = "off"
"agentes.permitidos" = ["claude-code", "codex", "opencode"]
```

## 4. Cofre de credenciais (`SecretVault`)

| Backend | Quando |
|---|---|
| Secret Service (libsecret: GNOME Keyring, KWallet, KeePassXC) | Desktop (padrão) |
| `systemd-creds` | Devbox ou servidor headless |
| Arquivo 0600 | Só com aceite explícito; é o comportamento atual de `connectors/secrets.json` |

- **Migração única (F2):** `connectors/secrets.json` → cofre, depois remoção segura do arquivo.
- **Injeção na hora:** env do processo do agente ou header do MCP. Nunca no worktree.
- **Redação** em logs, transcrições e eventos: valores conhecidos + padrões de alta entropia.
- **Credenciais dos próprios agentes** continuam nos diretórios de conta que as CLIs gerenciam; a sandbox expõe só a conta da tarefa.

## 5. Auditoria

- `ev_events` só recebe inserções e ganha `prev_hash`/`hash` (cadeia SHA-256 sobre JSON canônico, módulo `events` v5).
- `zabotctl audit verify` confere a cadeia. Exportação em JSONL, journald/syslog e OTLP (F3: SIEM).
- **Registra:**
  - quem: principal ou usuário;
  - o quê: ação e alvo;
  - decisão: regra ou pessoa (`po_approvals.decided_by_rule_id`);
  - efeitos: diffs dos checkpoints, comandos via `terminal/*`, log do proxy;
  - custo: `te_task_usage`.

## 6. On-prem e offline (F3)

- Allowlist de fornecedores e endpoints (ex.: só endpoints corporativos ou modelos locais).
- Modelos locais (Ollama, LM Studio, já detectados em `Runtimes`) via agentes nativos que aceitam provedor local (ex.: OpenCode). Continua sendo agente nativo (INV-01).
- Espelhos APT/RPM internos, telemetria travada em off, proxy e CA corporativos (`HTTPS_PROXY` + CA do sistema).
- Retenção: expurgo de transcrições e blobs após N dias, por política.
