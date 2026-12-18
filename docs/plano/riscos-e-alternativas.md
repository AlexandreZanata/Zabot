---
id: plano-riscos
titulo: Riscos, pegadinhas e alternativas descartadas
status: vigente
atualizado: 2026-12-18
---

# Riscos e alternativas

## Riscos e pegadinhas

| ID | Risco | Mitigação |
|---|---|---|
| R-01 | Colisão com o zabot 0.6.x: pacote `zabot`, `/opt/zabot`, `zabot.desktop`, origem APT com unattended-upgrades, `~/.local/share/zabot` | Identidade própria (ADR-0002); INV-12; grep de caminhos fixos no CI |
| R-02 | `src/core/Bots.cpp` usa `/opt/zabot/node/bin/node` (Node do 0.6.x) | Caminho vindo do prefixo do manifesto na F0 |
| R-03 | A permissão ACP é cooperativa | Sandbox obrigatória (ADR-0003, INV-08) |
| R-04 | `session/load` não existe em todo agente | Prompt de continuação como caminho de primeira classe (`ResumeManager`) |
| R-05 | MCP-over-ACP é extensão do protocolo, não universal | Fallback `zabot-hub-bridge` (ADR-0009) |
| R-06 | Ubuntu 24.04+ restringe namespaces de usuário sem privilégio | Perfil AppArmor no deb/RPM; AppImage cai para só Landlock |
| R-07 | Sandboxes próprias dos agentes falham aninhadas (Claude Code usa bubblewrap; Codex usa Landlock/seccomp) | Desligar a do agente quando a do Zabot está ativa, ou permitir userns aninhado; matriz de testes |
| R-08 | O `.git` comum precisa ser gravável na sandbox (objetos e refs) | `config` e `hooks` remontados somente leitura; refs fora de `refs/heads/zabot/*` e `refs/zabot/*` rejeitadas |
| R-09 | Worktrees: mesma branch em dois worktrees, submódulos/LFS, disco, indexação de IDEs | Branch por tarefa; caches compartilhados; reflink; `git worktree prune`; TTL de limpeza |
| R-10 | Pool quente consome memória (um CLI Node por sessão quente) | `quentes_max`, TTL de ociosidade, expulsão por PSI, sem aquecer conta sem cota |
| R-11 | Paralelismo multiplica custo e esbarra em limite de taxa por conta | Vagas por conta, filtro de cota no roteador, orçamentos por run/tarefa |
| R-12 | SQLite em home NFS | `locking_mode=EXCLUSIVE` (escritor único) ou banco em disco local |
| R-13 | QtSql sem controle de FTS5 e backup | SQLite próprio pela API C (ADR-0007) |
| R-14 | Context properties são invisíveis ao `qmllint`; quebras só em runtime | Auditoria de superfície QML no CI; registro como singleton só se provar equivalência |
| R-15 | Wayland: área de transferência exige foco; ativação de janela | Área de transferência só na UI; xdg-activation |
| R-16 | UI e daemon em versões diferentes após atualização parcial | Handshake `core/hello` + `UpdateRequiredOverlay` |
| R-17 | WebEngine é pesado e vive na UI | Sem UI aberta, as ferramentas `browser_*` respondem "indisponível"; worker headless avaliado após a F2 |
| R-18 | Ferramentas que ignoram `HTTPS_PROXY` quebram no modo `restrita` | Falham fechado (seguro); documentar exceções por política |
| R-19 | Metas de latência medidas só com o agente falso escondem custo real de fornecedor | Medição contínua em produção (`te_handoffs`) e testes noturnos com agentes reais |

## Alternativas descartadas

| Alternativa | O que se ganharia | Por que foi descartada |
|---|---|---|
| Monólito permanente | Simplicidade | Perde retomada sem UI, headless, atualização sem matar turnos, isolamento de segredos |
| UI web (Tauri/Electron, como o desktop do OpenCode) | Cliente web de graça | Viola o requisito de manter o visual QML |
| `opencode serve` como núcleo | Sessões e ferramentas prontas | Prende a um harness, traz Node ao núcleo, perde o multi-fornecedor; o OpenCode entra como agente ACP |
| Loop de LLM próprio | Controle fino de contexto | Contraria a diretriz de agentes nativos (ADR-0004); perde harnesses e assinaturas |
| Spawn de agente por mensagem | Simplicidade | Segundos por handoff; contraria ADR-0005 |
| D-Bus como IPC principal | Integração nativa | Ruim para streaming e schema; fica só para o desktop |
| Qt Remote Objects | Sincronia automática de propriedades | Prende o protocolo ao Qt e tem versionamento frágil |
| gRPC local | Stubs gerados | Toolchain pesado para IPC local |
| Event sourcing completo com replay | Reconstrução total do estado | Custo alto; outbox + projeções basta |
| Contêiner por tarefa como padrão | Isolamento e toolchain reprodutível | Lento, integra mal com toolchains locais; opcional na F3 |
| Flatpak | Distribuição ampla | Precisa de ferramentas do host e de criar a própria sandbox |
| Compartilhar o `zabot.db` do 0.6.x | Mesmas conversas nos dois apps | Escrita concorrente e migrações cruzadas |
