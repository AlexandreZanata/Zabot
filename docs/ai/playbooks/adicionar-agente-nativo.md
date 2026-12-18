---
id: playbook-agente-nativo
titulo: Adicionar um agente nativo ao catálogo
status: vigente
atualizado: 2026-12-18
relacionados: [arq-agentes-nativos, ADR-0004, ADR-0005]
---

# Playbook: novo agente nativo

**Use quando:** uma CLI nova fala ACP e deve entrar no rodízio.

## Passos

1. **Catálogo [existe]:** adicione a chamada `add("<id>", "<Nome>", "<descrição>", "<comando>", …)` no catálogo embutido de `src/core/Bots.cpp` (a partir da linha 49). **Alvo [planejado: F0]:** `src/core/agents/AgentCatalog`.
2. **Lançamento:**
   - runtime gerenciado (pacote npm em `runtimes/lock.json`) ou comando no PATH;
   - argumentos ACP específicos (ex.: o Gemini usa `--experimental-acp`);
   - variável de diretório da conta, se a CLI tiver (`*_HOME`, `*_CONFIG_DIR`).
3. **Logo:** SVG em `ui/assets/logos/<nome>.svg`, usado pela UI como `image://icon/logo-<nome>/<cor>`.
4. **Capacidades:** rode `Bots.probe("<id>")` (`initialize` + `session/new`) e confira o que vai para `ag_profiles`:
   - `loadSession`;
   - suporte a MCP-over-ACP;
   - modos e opções de configuração.
5. **Sandbox:**
   - teste o agente dentro do `zabot-sandbox` (F1+): diretório de conta montado, Node acessível, rede pelo proxy no modo restrito;
   - se a CLI tiver sandbox própria, documente como desligá-la quando a do Zabot estiver ativa.
6. **Uso e cota:** se o fornecedor expuser janela de uso, adicione o leitor no módulo `usage` para o roteador filtrar por cota.
7. **Manifesto:** acrescente o id em `docs/ai/manifest.yaml` → `agentes_nativos`.
8. **Testes:**
   - roteiro no `fake-acp-agent` imitando as capacidades declaradas;
   - teste noturno com a CLI real (opcional).

## Pronto quando

- [ ] O agente aparece no seletor de provedores e passa no `probe`.
- [ ] Entra no rodízio com as capacidades corretas e roda na sandbox.
- [ ] Manifesto atualizado.
