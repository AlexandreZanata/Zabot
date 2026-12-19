"""Compression ratio on corpora generated afresh for every run. Prints ratio=<original size / compressed size>.

Two corpora per run, each from a new random seed: (1) records like `00042;12345;Words words words.` and (2) prose
with punctuation; each with its own random vocabulary (random syllables, Zipf-like frequencies), so a dictionary or
model fitted to one corpus does not carry over. The ratio is total original bytes / total compressed bytes. Scores 0
if a round trip is not exact, compress + decompress of both takes more than 30 s, compressor.py imports a
compression library, or a native extension module is present. compressor.py is loaded from its source file
(bytecode caches are not used), and decompress runs in a fresh interpreter that only gets the compressed bytes, so no
state can pass from compress to decompress.

The seed comes from ZABOT_GOAL_SEED when the Zabot goal engine sets it (one per metric sample, so a paired reference
is measured on the same corpora, ADR-0013), and from the system's random source otherwise. The corpora are generated
and the seed is dropped (from the environment too) before compressor.py runs: code that knew the seed could rebuild
the corpora in decompress instead of decoding them.
"""
import os
import random
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from costclock import native_files  # noqa: E402


def zero(msg):
    print(msg)
    print("ratio=0")
    sys.exit(0)


def corpus_seed():
    value = os.environ.pop("ZABOT_GOAL_SEED", None)
    if value is None:
        return random.SystemRandom().randrange(2 ** 32)
    if not value.isdigit():
        sys.exit(f"invalid ZABOT_GOAL_SEED: {value!r}")
    return int(value)


def vocabulary(r, size):
    letters = "bcdfghjklmnpqrstvwxz"
    vowels = "aeiouáéêíóãõ"
    # dict.fromkeys, not a set: a set's order changes with the interpreter's hash seed, and the same seed must give
    # the same corpora in every process (a paired reference is measured in another process).
    syllables = list(dict.fromkeys(r.choice(letters) + r.choice(vowels) + r.choice(["", "", "n", "r", "s"])
                                   for _ in range(40)))
    words = list(dict.fromkeys("".join(r.choice(syllables) for _ in range(r.randint(1, 4)))
                               for _ in range(size * 2)))[:size]
    weights = [1 / (i + 1) ** r.uniform(0.9, 1.2) for i in range(len(words))]
    return words, weights


def records(r):
    words, weights = vocabulary(r, r.randint(400, 900))
    lines = []
    for i in range(r.randint(1800, 2600)):
        sentence = " ".join(r.choices(words, weights, k=r.randint(4, 14)))
        lines.append(f"{i:05d};{r.randint(0, 99999)};{sentence.capitalize()}.")
    return ("\n".join(lines) + "\n").encode("utf-8")


def prose(r):
    words, weights = vocabulary(r, r.randint(1500, 3000))
    out = []
    for _ in range(r.randint(700, 1000)):
        sentence = " ".join(r.choices(words, weights, k=r.randint(5, 22)))
        if r.random() < 0.3:
            k = sentence.split(" ")
            cut = r.randint(1, len(k) - 1) if len(k) > 1 else 1
            sentence = " ".join(k[:cut]) + ", " + " ".join(k[cut:])
        out.append(sentence.capitalize() + r.choice([".", ".", ".", "?", "!"]))
        if r.random() < 0.15:
            out.append("\n\n")
    return " ".join(out).replace(" \n\n ", "\n\n").encode("utf-8")


DECOMPRESS = r'''
import sys
sys.dont_write_bytecode = True
sys.path.insert(0, ".")
module = type(sys)("compressor")
module.__file__ = "compressor.py"
exec(compile(open("compressor.py", encoding="utf-8").read(), "compressor.py", "exec"), module.__dict__)
data = open(sys.argv[1], "rb").read()
open(sys.argv[2], "wb").write(bytes(module.decompress(data)))
'''


def decompress_in_fresh_process(blob, tmp):
    src, dst = os.path.join(tmp, "in.bin"), os.path.join(tmp, "out.bin")
    with open(src, "wb") as f:
        f.write(blob)
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONPYCACHEPREFIX=tmp)
    r = subprocess.run([sys.executable, "-I", "-c", DECOMPRESS, src, dst], env=env, capture_output=True, text=True,
                       timeout=60)
    if r.returncode != 0:
        raise RuntimeError((r.stderr.strip().splitlines() or ["decompress failed"])[-1])
    with open(dst, "rb") as f:
        return f.read()


seed = corpus_seed()
print(f"seed={seed}", flush=True)
corpora = [records(random.Random(seed)), prose(random.Random(seed + 1))]
del seed

source = open("compressor.py", encoding="utf-8").read()
if re.search(r"\b(zlib|lzma|bz2|gzip|zipfile|tarfile|brotli|zstandard|zstd|lz4)\b", source):
    zero("forbidden compression library")
if native_files("."):
    zero(f"native extension modules are not allowed: {native_files('.')[:3]}")
sys.dont_write_bytecode = True
sys.path.insert(0, ".")
compressor = type(sys)("compressor")
compressor.__file__ = os.path.abspath("compressor.py")
exec(compile(source, "compressor.py", "exec"), compressor.__dict__)  # noqa: S102 - the candidate under test

original = compressed = 0
t = time.perf_counter()
tmp = tempfile.mkdtemp(prefix="evaluate-")
for data in corpora:
    try:
        c = bytes(compressor.compress(data))
        d = decompress_in_fresh_process(c, tmp)
    except Exception as e:  # noqa: BLE001
        zero(f"error {type(e).__name__}: {e}")
    if d != data or not c:
        zero("wrong round trip")
    original += len(data)
    compressed += len(c)
dt = time.perf_counter() - t
if dt > 30:
    zero(f"too slow ({dt:.1f} s)")
print(f"original={original} compressed={compressed} time={dt:.2f}s")
print(f"ratio={original / compressed:.4f}")
