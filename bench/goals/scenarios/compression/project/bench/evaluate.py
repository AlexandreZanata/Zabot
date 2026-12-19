"""Measure the compression ratio on a fixed corpus. Prints ratio=<original size / compressed size>.

Scores 0 if the round trip does not return the original bytes, takes more than 30 s, or compressor.py
imports zlib, lzma, bz2, gzip, zipfile, tarfile, brotli, zstandard or lz4.
"""
import pathlib
import random
import re
import sys
import time

sys.path.insert(0, ".")
source = pathlib.Path("compressor.py").read_text(encoding="utf-8")
if re.search(r"\b(zlib|lzma|bz2|gzip|zipfile|tarfile|brotli|zstandard|zstd|lz4)\b", source):
    print("forbidden compression library")
    print("ratio=0")
    sys.exit(0)
import compressor  # noqa: E402

r = random.Random(42)
syllables = ["ca", "sa", "de", "pro", "men", "to", "ra", "li", "va", "con", "ter", "nos", "ção", "dor", "bem", "par"]
words = ["".join(r.choice(syllables) for _ in range(r.randint(1, 4))) for _ in range(600)]
weights = [1 / (i + 1) for i in range(len(words))]
lines = []
for i in range(2200):
    sentence = " ".join(r.choices(words, weights, k=r.randint(4, 14)))
    lines.append(f"{i:05d};{r.randint(0, 99999)};{sentence.capitalize()}.")
data = ("\n".join(lines) + "\n").encode("utf-8")
t = time.perf_counter()
try:
    c = compressor.compress(data)
    d = compressor.decompress(c)
except Exception as e:  # noqa: BLE001
    print(f"error {type(e).__name__}: {e}")
    print("ratio=0")
    sys.exit(0)
dt = time.perf_counter() - t
if d != data or dt > 30 or not c:
    print(f"wrong or slow round trip ({dt:.1f} s)")
    print("ratio=0")
    sys.exit(0)
print(f"original={len(data)} compressed={len(c)} time={dt:.2f}s")
print(f"ratio={len(data) / len(c):.4f}")
