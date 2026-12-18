---
id: playbook-extrair-servico
titulo: Extrair um serviço do monólito (Fase 0)
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0001, ADR-0007, arq-ui, INV-03, INV-04, INV-05]
---

# Playbook: extrair um serviço do monólito

**Objetivo da F0:** tirar domínio e IO dos ViewModels sem mudar comportamento nem QML.
**Ordem sugerida:** `store` → `chat` → `rooms` → `routines` → `connectors` → `agents` → `channels` → `usage` → `terminal` → `updates` → `hub`.

## Passos (um serviço por PR)

1. **Mapeie** em `docs/ai/modulos.yaml` (`origem:`) as funções e membros a mover. Liste os membros QML afetados com `grep -rn "<Objeto>\." ui/qml/`.
2. **Teste de caracterização primeiro:** antes de mover, escreva testes que capturem o comportamento atual. Use os ganchos `ZABOT_TEST_*` e o ACP falso com `ZABOT_DATA_DIR` temporário.
3. **Crie o serviço** em `src/core/<modulo>/`:
   - sem `QtGui`/`QtQuick`;
   - API assíncrona (sinais ou futures);
   - IO em thread de trabalho;
   - persistência via `store`.
4. **Exponha pela `CoreApi`** (comando ou consulta) e publique eventos (`docs/ai/eventos.yaml`).
5. **Transforme o ViewModel em adaptador.** Mesma superfície (INV-03); getters leem do `ClientStore`; comandos chamam a `CoreApi`.
6. **Remova o código morto** do arquivo antigo (`Features.cpp`/`Chat.cpp`). Remova também os bloqueios de UI conhecidos daquele trecho (`QEventLoop` aninhado, `waitForFinished`, `msleep`).
7. **Atualize** `modulos.yaml` (`estado`, `origem`) e o `CMakeLists.txt` (biblioteca `zabotcore`).

## Pronto quando

- [ ] Testes de caracterização e auditoria de superfície QML verdes.
- [ ] Nenhum diff em `ui/qml/`.
- [ ] Nenhum acesso a banco ou rede na thread da UI no trecho migrado.
- [ ] `modulos.yaml` atualizado.
