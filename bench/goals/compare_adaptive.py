#!/usr/bin/env python3
"""Compare independently verified 25-minute arms on the same held-out inputs."""

import argparse
import json
import math
from pathlib import Path
from statistics import median

SIZES = (1, 3, 5, 10)
MINUTES = (5, 10, 15, 20, 25)


def index_trials(rows, adaptive):
    indexed = {}
    for row in rows:
        if row.get("eligible") is not True:
            continue
        size = row["team"]
        if size not in (("adaptive",) if adaptive else SIZES):
            raise ValueError("Tamanho de equipe inválido.")
        if row["deadline"] - row["started"] != 1_500_000 or row["status"] != "limit_reached":
            continue
        key = (row["block"], size)
        if key in indexed:
            raise ValueError("Bloco com mais de uma medição para a mesma equipe.")
        scores = row["scores"]
        if len(scores) != 5 or not all(math.isfinite(v) and v > 0 for v in scores):
            raise ValueError("O bloco precisa de cinco medições positivas e finitas.")
        indexed[key] = row
    return indexed


def counts(row):
    return [sum(0 <= point["seconds"] <= minute * 60 for point in row["progress"]) for minute in MINUTES]


def pairs(adaptive, controls):
    """Use per-input ratios and only pair arms with the same author and input order."""
    fixed = index_trials(controls, False)
    result = []
    for (block, _), team in sorted(index_trials(adaptive, True).items()):
        for size in SIZES:
            solo = fixed.get((block, size))
            if not solo or team["author"] != solo["author"]:
                continue
            if not team.get("input_id") or team["input_id"] != solo.get("input_id"):
                continue
            ratios = [a / b for a, b in zip(team["scores"], solo["scores"])]
            usage, reference = team["usage"], solo["usage"]
            measured = all(u.get("total_tokens", 0) > 0 and not u.get("unmetered_turns") for u in (usage, reference))
            a, b = team["first_kept_s"], solo["first_kept_s"]
            result.append({
                "fixed": size, "block": block, "speed": median(ratios),
                "tokens": usage["total_tokens"] / reference["total_tokens"] if measured else None,
                "first_delta_s": a - b if a is not None and b is not None else None,
                "progress_delta": [x - y for x, y in zip(counts(team), counts(solo))],
                "failures_delta": team["failed_turns"] - solo["failed_turns"],
            })
    return result


def summary(matches):
    def typical(rows, key, unit):
        numbers = [r[key] for r in rows if r[key] is not None]
        return f"{median(numbers):+.2f}{unit}" if numbers else "—"

    lines = ["## Comparação pareada", "",
             "| Controle | Pares | Velocidade | Razão de tokens | Diferença até 1ª melhoria | Vitórias ≥3% |",
             "|---|---|---|---|---|---|"]
    for n in SIZES:
        rows = [p for p in matches if p["fixed"] == n]
        if rows:
            gain = 100 * (median(r["speed"] for r in rows) - 1)
            wins = sum(r["speed"] >= 1.03 for r in rows)
            tokens = typical(rows, "tokens", "×").lstrip("+")
            delay = typical(rows, "first_delta_s", " s")
            lines.append(f"| {n} | {len(rows)} | {gain:+.2f}% | {tokens} | {delay} | {wins} |")
        else:
            lines.append(f"| {n} | 0 | — | — | — | — |")
    if matches:
        lines += ["", "### Diferença acumulada de melhorias aceitas", "",
                  "| Bloco | Controle | 5 min | 10 min | 15 min | 20 min | 25 min | Falhas de turno |",
                  "|---|---|---|---|---|---|---|---|"]
        for p in matches:
            series = " | ".join(f"{v:+d}" for v in p["progress_delta"])
            lines.append(f"| {p['block']} | {p['fixed']} | {series} | {p['failures_delta']:+d} |")
    lines += ["", "As diferenças descontam o valor do controle. Tempo negativo indica antecipação. "
              "Só entram no cálculo do tempo os pares em que ambos melhoraram. "
              "A margem de 3% é exploratória. Tokens sem cobertura completa ficam fora da razão."]
    return lines


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Comparar equipes adaptativas e fixas.")
    parser.add_argument("adaptive", type=Path)
    parser.add_argument("fixed", type=Path)
    args = parser.parse_args()
    data = [json.loads(path.read_text())["trials"] for path in (args.adaptive, args.fixed)]
    print("\n".join(summary(pairs(*data))))
