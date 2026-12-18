## O que muda

<!-- Uma ou duas frases. Fase (F0–F3) e módulo de docs/ai/modulos.yaml. -->

## Por quê

<!-- Critério de aceite (AC-Fx-nn), ADR ou bug que motiva a mudança. -->

## Checklist (AGENTS.md §7)

- [ ] Nenhum diff em `ui/qml/`, ou EXT-1/EXT-2 com ADR e capturas antes/depois (INV-02)
- [ ] Superfície dos objetos de contexto preservada (INV-03)
- [ ] Sem bloqueio na thread da UI (INV-04)
- [ ] Banco só via `src/core/store/`; evento e projeção na mesma transação (INV-05, INV-06)
- [ ] Trabalho de agente só via agentes nativos ACP (INV-01); caminho entre agentes sem polling (INV-10)
- [ ] Testes com `ZABOT_DATA_DIR` temporário; sem segredos ou dados pessoais (INV-15)
- [ ] Docs e catálogos (`docs/ai/*.yaml`, `docs/protocolo/schemas/*.json`) atualizados no mesmo PR (INV-14)

## Como foi verificado

<!-- Comandos executados e resultado. -->
