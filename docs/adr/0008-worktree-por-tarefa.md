---
id: ADR-0008
titulo: Worktree git por tarefa, checkpoints e merge CAS
status: aceito
data: 2026-12-18
relacionados: [arq-orquestrador, INV-07]
substitui: null
---

# ADR-0008 — Worktree git por tarefa, checkpoints e merge CAS

## Contexto
- Tarefas paralelas no mesmo checkout se atropelam.
- O esquema já prevê `ws_workspaces` (`git_worktree` | `directory`), `ws_checkpoints` e `ws_merge_ops` (com `expected_target_rev`).

## Decisão
1. **Um worktree por tarefa:**
   - `git worktree add -b zabot/<run>/<slug> <dados>/workspaces/<projeto>/<tarefa> <base_ref>`;
   - criação especulativa ao planejar (ADR-0005);
   - modos `new`, `inherit` (mesmo worktree do pai) e `readonly`.
2. **Checkpoint por turno** em `refs/zabot/cp/<tarefa>/<turno>`, com índice temporário (`GIT_INDEX_FILE`), sem tocar no índice nem na branch do usuário.
3. **Merge filho → pai** com `git merge-tree --write-tree` e `git update-ref <ref> <novo> <esperado>` (CAS). Conflito vira tarefa de resolução ou `input_required`.
4. **Git interno** com `-c core.hooksPath=/dev/null`. Hooks do repositório só rodam na sandbox, se a política permitir.
5. **Caches** de toolchain compartilhados; reflink em btrfs/XFS.

## Consequências
- **Ganhos:** paralelismo seguro; desfazer por turno; integração atômica; trilha auditável.
- **Custos:**
  - requer git ≥ 2.38;
  - mais disco;
  - pegadinhas: a mesma branch não pode estar em dois worktrees; submódulos/LFS; limpeza com `git worktree prune`.

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Diretórios copiados | Lento e sem histórico |
| Branches no mesmo checkout | Tarefas paralelas colidem |
| Snapshots fora do git | Perde integração natural com PR e diff |

## Verificação
- AC-F1-01: 3 tarefas paralelas em 3 worktrees → merge CAS → PR draft.
- AC-F1-03: desfazer por turno restaura exatamente o checkpoint.
