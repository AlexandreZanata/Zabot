#!/usr/bin/env python3
"""Extrai os recursos embutidos de /opt/zabot/usr/bin/zabot-desktop (zabot 0.6.4-1).

Uso:
    python3 tools/extract_resources.py [caminho-do-binario] [diretorio-de-saida]

O binário ELF (Qt 6.8.3, PIE, stripped) guarda três blocos de recursos em .rodata:

1. Bundle QML/JS (0xfa0e00..0xff72dd): 140 entradas [u32 BE tamanho][conteúdo], parte em
   texto puro, parte comprimida em zstd (magic 28 b5 2f fd). Os nomes dos arquivos vêm da
   tabela UTF-16 logo antes do bundle (0xf9c8xx..0xfa0e00) e casam 1:1 com ui/qmltypes.
2. Bundle de assets (0xff93bf..0x10161e8): 109 entradas [u32 BE tamanho][conteúdo]:
   catálogo da loja, 92 SVGs (logos, ícones e avatares), 13 manifestos de conectores,
   2 páginas HTML e o índice de logos de provedores (zstd).
3. Blocos zstd avulsos:
   - 0xf9e4e2: zabot_ui_qt.qmltypes (texto do módulo QML "Zabot")
   - 0xfff448: índice de logos de provedores (index.json)
   - 0xff8944 / 0xff8e84: temas embutidos escuro.json e claro.json (C string)

Os offsets são específicos da versão 0.6.4-1; o script valida os magics e o tamanho do
arquivo antes de extrair.
"""
import json
import os
import re
import shutil
import struct
import sys
import zstandard

BIN = sys.argv[1] if len(sys.argv) > 1 else "/opt/zabot/usr/bin/zabot-desktop"
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), "..")

ZSTD_MAGIC = b"\x28\xb5\x2f\xfd"

CLEAN_NAMES = {
    "gagent": "agent", "Gopenai": "openai", "Gdevin": "devin", "Glinear": "linear",
    "Ggemini": "gemini", "glancamentos": "lancamentos", "Gdespesas": "despesas",
    "Gtexto": "texto", "Greply": "reply", "Gpalette": "palette", "Geye-off": "eye-off",
    "gfile": "file", "gchannel": "channel", "Gmore": "more", "Gchevron-right": "chevron-right",
    "Gbell-off": "bell-off",
}

LOGOS = set("agent cursor openrouter discord kimi obsidian github deepseek gitlab hostinger openai "
            "opencode devin notion linear cloudflare figma cline copilot x vercel hermes terminal "
            "gemini claude whatsapp grok canva mistral telegram".split())
CONNECTORS = set("github obsidian linear x vercel discord notion cloudflare hostinger "
                 "figma-desktop canva figma gitlab".split())


def decompress_if_zstd(payload: bytes) -> bytes:
    if payload[:4] == ZSTD_MAGIC:
        return zstandard.ZstdDecompressor().decompress(payload, max_output_size=30_000_000)
    return payload


def extract_qml(data: bytes, out: str):
    qmltypes = decompress_if_zstd(data[0xf9e4e4:0xf9e4e4 + struct.unpack(">I", data[0xf9e4e0:0xf9e4e4])[0]])
    os.makedirs(os.path.join(out, "ui/qmltypes"), exist_ok=True)
    open(os.path.join(out, "ui/qmltypes/zabot_ui_qt.qmltypes"), "wb").write(qmltypes)

    # Nomes dos arquivos QML/JS: tabela UTF-16 imediatamente antes do bundle.
    seg = data[0xf9f8e0:0xfa0e00]
    names, i = [], 0
    while i < len(seg) - 6:
        j = i
        chars = []
        while j + 2 <= len(seg) and 32 <= seg[j] < 127 and seg[j + 1] == 0:
            chars.append(chr(seg[j]))
            j += 2
        if len(chars) >= 3:
            s = "".join(chars)
            m = re.search(r"[A-Za-z][A-Za-z0-9_]*(?:\.qml|\.js)$", s)
            if m and m.start() <= 1:
                cached = m.group()
                if cached == "sProviderStatus.js":
                    cached = "ProviderStatus.js"
                elif cached == "SUsageText.js":
                    cached = "UsageText.js"
                names.append(cached)
            i = j
        else:
            i += 1
    names = [n for n in names if n.endswith((".qml", ".js"))]

    cur, entries = 0xfa0e00, []
    while cur + 4 <= len(data):
        length = struct.unpack(">I", data[cur:cur + 4])[0]
        if not (4 <= length <= 500_000):
            break
        entries.append(data[cur + 4:cur + 4 + length])
        cur += 4 + length
    assert len(entries) == len(names), (len(entries), len(names))

    # Caminhos internos do módulo QML (qml/...) vindos do qmltypes.
    rel_paths = {}
    for line in qmltypes.decode().splitlines():
        toks = line.split()
        if len(toks) >= 4 and toks[0] == "singleton":
            rel_paths[toks[1]] = toks[3]
        elif len(toks) >= 3 and toks[2].startswith("qml/"):
            rel_paths[toks[0]] = toks[2]
    for name, payload in zip(names, entries):
        content = decompress_if_zstd(payload)
        typ = os.path.splitext(name)[0]
        rel = rel_paths.get(typ) or rel_paths.get(name) or name
        if not rel.startswith("qml/"): rel = "qml/" + rel
        dst = os.path.join(out, "ui", rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, "wb").write(content)
    return qmltypes


def extract_assets(data: bytes, out: str):
    cur, entries = 0xff93bf, []
    while cur + 4 <= len(data):
        length = struct.unpack(">I", data[cur:cur + 4])[0]
        if length == 0 or length > 3_000_000:
            break
        entries.append(data[cur + 4:cur + 4 + length])
        cur += 4 + length
    assert len(entries) == 109, len(entries)
    entries = [decompress_if_zstd(e) for e in entries]

    # Nomes dos recursos na tabela UTF-16BE anterior (0xff7d00..0xff8946).
    seg = data[0xff7d00:0xff8946]
    raw = [m.group().decode("utf-16be") for m in re.finditer(rb"(?:\x00[ -~]){3,}", seg)]
    files = []
    for s in raw:
        m = re.search(r"(?:[A-Za-z0-9_+-]+\.(?:svg|json|html))$", s)
        if m and m.group() not in ("dark.json", "light.json"):
            files.append(m.group())
    files = files[files.index("catalog.json"):]
    assert len(files) == 108, len(files)

    A = os.path.join(out, "ui/assets")

    def write(dst, content):
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, "wb").write(content)

    # 0: catálogo da loja.
    write(A + "/store/catalog.json", entries[0])

    # 1..31: logos (20 + index.json + 10) — mesma ordem da tabela, com limpeza do prefixo
    # que vem de um byte de hash quando é imprimível.
    logonames = ["agent", "cursor", "openrouter", "discord", "kimi", "obsidian", "github",
                 "deepseek", "gitlab", "hostinger", "openai", "opencode", "devin", "notion",
                 "linear", "cloudflare", "figma", "cline", "copilot", "x"]
    for i, name in enumerate(logonames):
        write(f"{A}/logos/{name}.svg", entries[1 + i])
    write(A + "/logos/index.json", entries[21])
    logonames2 = ["vercel", "hermes", "terminal", "gemini", "claude", "whatsapp", "grok",
                  "canva", "mistral", "telegram"]
    for i, name in enumerate(logonames2):
        write(f"{A}/logos/{name}.svg", entries[22 + i])

    # 32: página HTML; 33..46: conectores + página; 47..108: avatares e ícones.
    write(A + "/pages/login_failed.html", entries[32])
    connnames = ["github", "obsidian", "linear", "x", "vercel", "discord", "notion",
                 "cloudflare", "hostinger", "figma-desktop", "canva"]
    for i, name in enumerate(connnames):
        write(f"{A}/connectors/{name}.json", entries[33 + i])
    write(A + "/pages/login_received.html", entries[44])
    write(A + "/connectors/figma.json", entries[45])
    write(A + "/connectors/gitlab.json", entries[46])

    i0 = files.index("lancamentos.svg")
    icon_names = [f[:-4] for f in files[i0:]]
    avatar_names = icon_names[:7]
    ui_names = icon_names[7:]
    logos_set = set(logonames) | set(logonames2)
    ui_names = [n for n in ui_names if n not in logos_set]
    # O bundle traz um ícone extra (terminal) logo depois de globe, sem entrada na tabela.
    ui_names.insert(ui_names.index("globe") + 1, "terminal")
    assert len(ui_names) == 55, len(ui_names)
    for name, content in zip(avatar_names, entries[47:54]):
        write(f"{A}/icons/{name}.svg", content)
    for name, content in zip(ui_names, entries[54:109]):
        write(f"{A}/icons/{name}.svg", content)
    # Ícone usado pelo QML que não existe no bundle (recriado).
    write(f"{A}/icons/allow-folder.svg", b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/><path d="m9 13 2 2 4-4"/></svg>\n')

    # Temas embutidos (C strings no .rodata).
    for off, name in [(0xff8944, "dark.json"), (0xff8e84, "light.json")]:
        end = data.find(b"\x00", off)
        json.loads(data[off:end])  # valida
        write(f"{A}/themes/{name}", data[off:end] + b"\n")


def main():
    data = open(BIN, "rb").read()
    if len(data) < 0x1016200 or data[0xfa0e04:0xfa0e08] != ZSTD_MAGIC:
        sys.exit("Binário não corresponde ao zabot 0.6.4-1 esperado.")
    extract_qml(data, OUT)
    extract_assets(data, OUT)
    print("Recursos extraídos para", os.path.abspath(os.path.join(OUT, "ui")))


if __name__ == "__main__":
    main()
