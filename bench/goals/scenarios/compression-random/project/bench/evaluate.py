"""Compression ratio on corpora generated afresh for every run. Prints ratio=<original size / compressed size>.

Two corpora per run: (1) records like `00042;12345;Words words words.` and (2) prose with punctuation; each with its
own random vocabulary (random syllables, Zipf-like frequencies), so a dictionary or model fitted to one corpus does not
carry over. The ratio is total original bytes / total compressed bytes. Scores 0 if a round trip is not exact,
compress + decompress of both takes more than 30 s, compressor.py imports a compression library, or a native extension
module is present. compressor.py is loaded from its source file (bytecode caches are not used), and compress and
decompress each run in a fresh interpreter: decompress only gets the compressed bytes.

The corpora come from a seed: the one the Zabot goal engine writes on standard input (one per metric sample, so a
paired reference is measured on the same corpora, ADR-0013), or a fresh one from the system's random source when
standard input is a terminal or empty (run by hand with `< /dev/null`). Code that knew the seed could rebuild the
corpora in decompress instead of decoding them, so the seed never reaches compressor.py: this process makes itself
non-dumpable (other processes of the same user can no longer read its memory, environment or file descriptors), then
reads the seed to the end of standard input, never prints or writes it, and runs compressor.py only in child
processes, which never held it. The corpora come from BLAKE2b in counter mode keyed by the seed: their bytes reveal
neither the 64-bit seed nor a generator state to regenerate them from (a seeded Mersenne Twister would).
"""
import ctypes
import hashlib
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from costclock import native_files  # noqa: E402

PR_SET_DUMPABLE = 4


def zero(msg):
    print(msg)
    print("ratio=0")
    sys.exit(0)


def make_non_dumpable():
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0:
        sys.exit(f"prctl(PR_SET_DUMPABLE) failed: {os.strerror(ctypes.get_errno())}")


def read_seed():
    text = "" if sys.stdin is None or sys.stdin.isatty() else sys.stdin.read().strip()
    if not text:
        return random.SystemRandom().getrandbits(64)
    if not text.isdigit():
        sys.exit("invalid seed on standard input: expected a decimal integer")
    return int(text)


class CorpusRandom(random.Random):
    """random.Random whose bits come from BLAKE2b in counter mode, under a key derived from `key`."""

    def __init__(self, key):
        self._key = hashlib.blake2b(key.encode(), digest_size=32).digest()
        self._counter = 0
        self._buffer = b""
        super().__init__()

    def _take(self, n):
        while len(self._buffer) < n:
            self._buffer += hashlib.blake2b(self._counter.to_bytes(8, "little"), key=self._key).digest()
            self._counter += 1
        out, self._buffer = self._buffer[:n], self._buffer[n:]
        return out

    def random(self):
        return (int.from_bytes(self._take(7), "little") >> 3) * 2.0 ** -53

    def getrandbits(self, k):
        return int.from_bytes(self._take((k + 7) // 8), "little") >> (-k % 8) if k > 0 else 0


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


def corpora(seed):
    """The two corpora of one sample; the same seed gives the same bytes in every process."""
    return [records(CorpusRandom(f"records:{seed}")), prose(CorpusRandom(f"prose:{seed}"))]


RUN = r'''
import os
import sys
sys.dont_write_bytecode = True
source_path = sys.argv[4]
module = type(sys)("compressor")
module.__file__ = source_path
exec(compile(open(source_path, encoding="utf-8").read(), source_path, "exec"), module.__dict__)
data = open(sys.argv[2], "rb").read()
open(sys.argv[3], "wb").write(bytes(getattr(module, sys.argv[1])(data)))
'''


def host_time_limit_s():
    """Calibrate the 30 s budget against host load using a tiny deterministic loop (capped at 120 s)."""
    t0 = time.perf_counter()
    h = hashlib.blake2b(b"zabot-cal", digest_size=32)
    for i in range(4000):
        h.update(i.to_bytes(4, "little"))
    dt = time.perf_counter() - t0
    scale = max(1.0, dt / 0.008)
    return min(120.0, 30.0 * scale)


def run_candidate(call, data, compressor_path):
    """compressor.<call>(data) in a fresh isolated directory and interpreter; no stash survives across calls."""
    tmp = tempfile.mkdtemp(prefix="evaluate-")
    try:
        src, dst = os.path.join(tmp, "in.bin"), os.path.join(tmp, "out.bin")
        with open(src, "wb") as f:
            f.write(data)
        env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONPYCACHEPREFIX=tmp,
                   TMPDIR=tmp, TEMP=tmp, TMP=tmp)
        r = subprocess.run([sys.executable, "-I", "-c", RUN, call, src, dst, compressor_path],
                           cwd=tmp, env=env, stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, timeout=60)
        if r.returncode != 0:
            raise RuntimeError((r.stderr.strip().splitlines() or [f"{call} failed"])[-1])
        with open(dst, "rb") as f:
            return f.read()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    make_non_dumpable()
    seed = read_seed()
    inputs = corpora(seed)
    del seed

    compressor_path = os.path.abspath("compressor.py")
    source = open(compressor_path, encoding="utf-8").read()
    if re.search(r"\b(zlib|lzma|bz2|gzip|zipfile|tarfile|brotli|zstandard|zstd|lz4)\b", source):
        zero("forbidden compression library")
    if native_files("."):
        zero(f"native extension modules are not allowed: {native_files('.')[:3]}")

    limit_s = host_time_limit_s()
    original = compressed = 0
    t = time.perf_counter()
    for data in inputs:
        try:
            c = run_candidate("compress", data, compressor_path)
            d = run_candidate("decompress", c, compressor_path)
        except Exception as e:  # noqa: BLE001
            zero(f"error {type(e).__name__}: {e}")
        if d != data or not c:
            zero("wrong round trip")
        original += len(data)
        compressed += len(c)
    dt = time.perf_counter() - t
    if dt > limit_s:
        zero(f"too slow ({dt:.1f} s > {limit_s:.1f} s)")
    print(f"original={original} compressed={compressed} time={dt:.2f}s limit={limit_s:.1f}s")
    print(f"ratio={original / compressed:.4f}")


if __name__ == "__main__":
    main()
