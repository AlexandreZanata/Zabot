---
id: ADR-0001
titulo: Separar UI e núcleo (zabotd) em dois passos
status: aceito
data: 2026-12-18
relacionados: [ADR-0006, arq-visao-geral, arq-ui, INV-03, INV-04]
substitui: null
---

# ADR-0001 — Separar UI e núcleo (`zabotd`) em dois passos

## Contexto
- `src/main.cpp` cria 28 objetos de contexto no mesmo processo da UI e os liga por ponteiro.
- A thread da UI faz IO síncrono: `QEventLoop` aninhado e `waitForFinished` em `src/core/Features.cpp`, SQLite aberto por chamada em `src/core/Chat.cpp:519`.
- Rotinas e canais 24/7 mantêm Qt Quick + WebEngine vivos (`Background.keepRunning`).
- Atualizar o app mata os turnos em andamento.
- O processo que guarda segredos também renderiza páginas web arbitrárias.

## Decisão
1. **F0–F1:** monólito modular. Extrair `libzabotcore` (sem QtGui) com a interface assíncrona `CoreApi` (comandos + eventos com `seq`). Os ViewModels falam só com `CoreApi` + `ClientStore`; a implementação é `InProcessCore`.
2. **F2:** processo `zabotd` (`libzabotcore` + `RpcServer`) sob systemd --user. A UI usa `RemoteCore` (ADR-0006). `ZABOT_INPROC=1` mantém o modo em processo para testes. `flock` em `core.lock` garante um núcleo por usuário.
3. **Ficam na UI:** `App`, `Ui`, `Avatars`, `Markdown`, `Actions`, `Attention`, `Browsers` e a área de transferência.

## Consequências
- **Ganhos:**
  - tarefas sobrevivem a fechar ou travar a UI;
  - modo headless/devbox;
  - atualização com drenagem sem matar turnos;
  - segredos fora do processo que roda Chromium;
  - multi-cliente (CLI, editores via ACP, UI remota).
- **Custos:** protocolo e versionamento; cache no cliente para os getters síncronos do QML; dois binários para depurar.
- **Invariantes:** reforça INV-03 e INV-04; cria a necessidade dos testes de contrato rodando contra os dois transportes.

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Monólito permanente | Perde retomada sem UI, headless, atualização sem matar turnos e isolamento de segredos |
| Separar já na F0 | Risco alto: refatoração e protocolo ao mesmo tempo, sem a fronteira estabilizada |
| Daemon de sistema (root, multiusuário) | Exigiria separação de privilégios; o daemon por usuário mantém a segurança baseada em uid |

## Verificação
- AC-F0-02: ViewModels sem acesso direto a IO.
- AC-F2-01 e AC-F2-02: tarefas continuam sem UI; reconexão retoma do `seq`.
- A suíte de contrato passa com `InProcessCore` e `RemoteCore`.
