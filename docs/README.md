# Documentação do Zabot

Documentação **AI-first**: escrita para que agentes de IA (e pessoas) achem a resposta certa lendo pouco. Toda página tem
frontmatter (`id`, `status`, `atualizado`, `relacionados`), IDs estáveis (`INV-nn`, `ADR-nnnn`, `SLO-nn`…) e caminhos exatos.
Os catálogos em `docs/ai/` são legíveis por máquina e fazem parte do contrato (INV-14).

## Como as páginas se organizam

| Pasta | Conteúdo | Quando ler |
|---|---|---|
| [`ai/`](ai/) | Manifesto, módulos, eventos, glossário e playbooks | Sempre comece pelo [`manifest.yaml`](ai/manifest.yaml) |
| [`arquitetura/`](arquitetura/) | Arquitetura-alvo por tema | Antes de desenhar ou alterar um módulo |
| [`protocolo/`](protocolo/) | Protocolos core-rpc e ferramentas do hub, com JSON Schema | Ao tocar em IPC ou ferramentas MCP |
| [`adr/`](adr/) | Decisões de arquitetura | Antes de contrariar qualquer decisão |
| [`plano/`](plano/) | Fases, critérios de aceite, riscos e alternativas | Ao planejar trabalho |
| [`baseline/`](baseline/) | Como o código está hoje | Ao refatorar o que já existe |
| [`status.md`](status.md) | O que foi implementado e verificado na base | Para saber o que já funciona |

## Regras de manutenção

1. **Fonte da verdade:** para o estado atual, o código manda; para o alvo, os ADRs e `docs/arquitetura/`. Divergência = bug de documentação.
2. **Mesmo PR:** mudou comportamento, contrato, tabela, evento ou ferramenta → atualize a página e o catálogo no mesmo PR.
3. **Status:** `vigente` (vale agora), `proposto` (aguardando decisão), `obsoleto` (mantido por histórico, com link para o substituto).
4. **Concisão:** tabelas e listas em vez de prosa longa; um fato em um lugar só, com links para ele.
