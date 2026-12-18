---
id: ADR-0003
titulo: Sandbox obrigatória por padrão; deb e RPM como canais oficiais
status: aceito
data: 2026-12-18
relacionados: [arq-seguranca, arq-linux, INV-07, INV-08]
substitui: null
---

# ADR-0003 — Sandbox obrigatória por padrão; deb e RPM oficiais

## Contexto
- A permissão ACP é cooperativa (INV-08). Hoje os agentes rodam sem isolamento e com `terminal: false` (`src/core/AcpClient.cpp:74`); os comandos deles não passam por nenhuma política.
- No Ubuntu 24.04+, namespaces de usuário sem privilégio exigem perfil AppArmor.

## Decisão
1. Toda tarefa roda em **worktree próprio + `zabot-sandbox` + escopo systemd** (INV-07):
   - F1: Landlock + `no_new_privs` + seccomp + cgroup;
   - F2: bwrap (namespaces de mount/pid/ipc) + proxy de rede.
2. **Rede:** `aberta` por padrão no MVP; `restrita` (netns + proxy com allowlist) e `offline` disponíveis e forçáveis por política gerenciada.
3. **Canais oficiais:** deb (APT) e RPM (dnf) com perfil AppArmor para o `zabot-sandbox`. AppImage só para experimentar (sandbox reduzida a Landlock). Sem Flatpak.
4. Desligar a sandbox exige regra de política explícita, registrada na auditoria.

## Consequências
- **Ganhos:** garantia de kernel contra escrita fora do worktree, leitura de `~/.ssh` e de segredos, e exfiltração (no modo restrito).
- **Custos:**
  - alguns agentes ou ferramentas exigem ajuste (sandboxes próprias aninhadas, ferramentas que ignoram proxy);
  - não há instalação sem root com isolamento completo;
  - mais trabalho de empacotamento (deb + RPM + AppArmor).

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Confiar só na permissão ACP | Contornável pelo agente |
| Contêiner (podman) por tarefa como padrão | Isola melhor, mas é lento e se integra mal às toolchains locais; fica como opção na F3 |
| Flatpak | Precisa de ferramentas do host e de criar a própria sandbox; `flatpak-spawn --host` anularia as duas coisas |

## Verificação
- AC-F1-04: agente tenta `echo x >> ~/.bashrc` e ler `~/.ssh/id_*` → negado.
- AC-F2-05: com rede restrita, host fora da allowlist → negado e auditado.
