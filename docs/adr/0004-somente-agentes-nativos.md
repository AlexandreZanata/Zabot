---
id: ADR-0004
titulo: Somente agentes nativos via ACP
status: aceito
data: 2026-12-18
relacionados: [arq-agentes-nativos, INV-01]
substitui: null
---

# ADR-0004 — Somente agentes nativos via ACP

## Contexto
- Diretriz do produto (2026-12-18): usar **sempre os agentes nativos**.
- O catálogo atual (`src/core/Bots.cpp`) tem 15 agentes que falam ACP: Claude Code, Codex, Gemini CLI, OpenCode, Cursor, Copilot, Cline, Qwen, Grok, Kimi, Devin, Mistral Vibe, Hermes, Antigravity e Freebuff.
- Cada um traz harness, ferramentas, modos e login/assinatura próprios.

## Decisão
1. Todo trabalho de agente (executar, planejar, revisar, resumir, compactar, criar bot por descrição) roda num **agente nativo via ACP** (INV-01).
2. O Zabot **não** chama APIs de inferência e não mantém loop de LLM próprio.
3. O "Orquestrador" é uma persona com agente nativo (ex.: Claude Code em modo plano) usando as ferramentas `task_*` do hub. O motor do `zabotd` é determinístico.
4. O Zabot usa os recursos nativos de cada agente (modos, opções, `session/load`, planos, ferramentas internas) em vez de reimplementá-los. As capacidades ficam em cache em `ag_profiles`.
5. Modelos locais entram por agentes nativos que aceitam provedor local (ex.: OpenCode com Ollama).

## Consequências
- **Ganhos:** qualidade e evolução dos harnesses de graça; uso das assinaturas do dev; troca de fornecedor sem reescrever nada.
- **Custos:**
  - menos controle fino do contexto;
  - dependência do suporte ACP de cada CLI (`loadSession`, MCP-over-ACP e `terminal/*` variam);
  - custo de memória de vários processos Node, mitigado pelos limites do pool (ADR-0005).

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Loop de LLM próprio | Perde harnesses e assinaturas; ganharia controle de contexto |
| Usar `opencode serve` como núcleo | Prende a um harness, traz Node ao núcleo, perde o multi-fornecedor; o OpenCode entra como um agente ACP |

## Verificação
- CI: grep de rotas e SDKs de inferência em `src/` (tabela de padrões em `docs/arquitetura/observabilidade-e-qualidade.md`, seção CI).
- Revisão: todo fluxo novo de "pensar" usa uma sessão ACP.
