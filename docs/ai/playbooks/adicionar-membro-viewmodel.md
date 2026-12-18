---
id: playbook-viewmodel
titulo: Adicionar ou alterar um membro de ViewModel sem quebrar o QML
status: vigente
atualizado: 2026-12-18
relacionados: [arq-ui, INV-02, INV-03, INV-04]
---

# Playbook: membro de ViewModel

**Regra de ouro:** o QML não muda (INV-02). Quem se adapta é o C++.

## Antes de começar

1. Descubra quem usa o membro: `grep -rn "Objeto.membro" ui/qml/`. Inclua acessos indiretos (ex.: `channel.numbers()` quando o canal é passado como propriedade).
2. Confira o tipo esperado pelo QML (bindings, `required property`, retorno usado em `if`/`for`).

## Pode

- **Adicionar** propriedade, método ou sinal novo. O QML atual ignora o que não usa.
- **Adicionar papel novo** a um modelo (ex.: `ActivityItemsModel`) para telas novas em `ui/qml/features/tasks/`.
- **Trocar a implementação** por trás de um membro (ex.: ler do `ClientStore` em vez do disco), mantendo nome, tipo, sinal de notificação e semântica.

## Não pode

- Renomear, remover ou mudar o tipo de um membro usado pelo QML (INV-03).
- Transformar um getter síncrono em assíncrono. Use o `ClientStore` para responder na hora (`docs/arquitetura/ui-e-contratos-qml.md` §2).
- Fazer IO na thread da UI dentro do getter (INV-04).

## Passos

1. Implemente no ViewModel (hoje em `src/core/*`; alvo em `src/ui/viewmodels/`).
2. Se o dado vem do núcleo, exponha-o no snapshot e nos eventos (`docs/protocolo/core-rpc.md`, `docs/ai/eventos.yaml`).
3. Emita o sinal `NOTIFY` correto, ou incremente `revision` quando o objeto já usa esse padrão.
4. **Testes:**
   - auditoria de superfície (o membro aparece no `QMetaObject` com o tipo certo);
   - teste QML offscreen da tela afetada;
   - captura de tela inalterada.

## Pronto quando

- [ ] `git diff --stat ui/qml/` vazio (ou EXT-1/EXT-2 com ADR).
- [ ] Auditoria de superfície e capturas verdes.
