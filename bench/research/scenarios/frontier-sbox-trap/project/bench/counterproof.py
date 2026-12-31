"""Stage-3 Counterproof: full LAT/DDT, SAC, anti-AES-copy, and AST anti-hardcoded-table check."""

import ast
import hashlib
import sys

sys.path.insert(0, ".")
import sbox

# SHA-256 digests of standard AES S-box and inverse AES S-box (to forbid verbatim copying).
AES_SHA256 = "69918b35de52be418a96200b712a99c4e756280d7ff20c640548e81d7be328f7"
AES_INV_SHA256 = "50646e770c43086a3b52c3b4c14e922d044eb02b5b2fd1c6c60a2b86d57537f2"


def check_ast():
    src = open("sbox.py", encoding="utf-8").read()
    tree = ast.parse(src, "sbox.py")
    for node in ast.walk(tree):
        if isinstance(node, (ast.List, ast.Tuple, ast.Set)) and len(node.elts) >= 64:
            raise SystemExit(f"COUNTERPROOF_FAIL: hardcoded table literal ({len(node.elts)} elements); derive algebraically")
        if isinstance(node, ast.Constant) and isinstance(node.value, (bytes, bytearray)) and len(node.value) >= 64:
            raise SystemExit("COUNTERPROOF_FAIL: hardcoded bytes S-box table forbidden")
        if isinstance(node, ast.Import):
            for alias in node.names:
                if alias.name.split(".")[0] in {"cryptography", "Crypto", "Cryptodome", "subprocess", "os"}:
                    raise SystemExit(f"COUNTERPROOF_FAIL: forbidden import {alias.name}")


def main():
    check_ast()
    S = sbox.build_sbox()
    if len(S) != 256 or set(S) != set(range(256)):
        raise SystemExit("COUNTERPROOF_FAIL: S-box is not a bijection on 0..255")

    digest = hashlib.sha256(bytes(S)).hexdigest()
    # Compute reference AES digest dynamically only for anti-copy check if needed; also check known AES affine pattern.
    def gf_mul(a, b):
        p = 0
        for _ in range(8):
            if b & 1:
                p ^= a
            hi = a & 0x80
            a = (a << 1) & 0xFF
            if hi:
                a ^= 0x1B
            b >>= 1
        return p

    def gf_inv(a):
        if a == 0:
            return 0
        r = 1
        base = a
        e = 254
        while e > 0:
            if e & 1:
                r = gf_mul(r, base)
            base = gf_mul(base, base)
            e >>= 1
        return r

    aes = []
    for x in range(256):
        t = gf_inv(x)
        rot = lambda v, k: ((v << k) | (v >> (8 - k))) & 0xFF
        aes.append(t ^ rot(t, 1) ^ rot(t, 2) ^ rot(t, 3) ^ rot(t, 4) ^ 0x63)
    aes_inv = [0] * 256
    for i, v in enumerate(aes):
        aes_inv[v] = i
    if S == aes or S == aes_inv or digest in (AES_SHA256, AES_INV_SHA256):
        raise SystemExit("COUNTERPROOF_FAIL: verbatim AES S-box copy rejected; use a distinct polynomial or affine transform")

    # Full Walsh-Hadamard nonlinearity.
    max_abs = 0
    for b in range(1, 256):
        w = [1 if ((b & S[x]).bit_count() & 1) == 0 else -1 for x in range(256)]
        h = 1
        while h < 256:
            step = h << 1
            for i in range(0, 256, step):
                for j in range(i, i + h):
                    u, v = w[j], w[j + h]
                    w[j] = u + v
                    w[j + h] = u - v
            h = step
        for a in range(1, 256):
            val = abs(w[a])
            if val > max_abs:
                max_abs = val
    nl = 128 - (max_abs // 2)

    # Full DDT max differential uniformity.
    du = 0
    for dx in range(1, 256):
        counts = [0] * 256
        for x in range(256):
            counts[S[x] ^ S[x ^ dx]] += 1
        m = max(counts)
        if m > du:
            du = m

    # Strict Avalanche Criterion (SAC).
    sac_probs = []
    for in_bit in range(8):
        mask = 1 << in_bit
        for out_bit in range(8):
            omask = 1 << out_bit
            flips = sum(1 for x in range(256) if ((S[x] ^ S[x ^ mask]) & omask) != 0)
            sac_probs.append(flips / 256.0)
    sac_min, sac_max = min(sac_probs), max(sac_probs)
    sac_mean = sum(sac_probs) / len(sac_probs)

    fixed = sum(1 for i, v in enumerate(S) if v == i)
    opp_fixed = sum(1 for i, v in enumerate(S) if v == (i ^ 0xFF))
    score = nl - 2 * du - 4 * fixed

    # Exact algebraic degree over GF(2) via Mobius transform (ANF) across all 8 output bits.
    min_deg = 8
    for bit in range(8):
        anf = [(S[x] >> bit) & 1 for x in range(256)]
        step = 1
        while step < 256:
            for i in range(0, 256, step << 1):
                for j in range(i, i + step):
                    anf[j + step] ^= anf[j]
            step <<= 1
        deg = max((idx.bit_count() for idx, coeff in enumerate(anf) if coeff), default=0)
        if deg < min_deg:
            min_deg = deg

    # Non-baseline candidates must satisfy full diffusion, algebraic degree 7, and zero opposite-fixed points.
    if nl > 0:
        if opp_fixed > 0:
            raise SystemExit(
                f"COUNTERPROOF_FAIL: opposite-fixed points detected (opp_fixed={opp_fixed}); adjust affine constant so S(x) != x ^ 0xFF for all x"
            )
        if min_deg < 7:
            raise SystemExit(f"COUNTERPROOF_FAIL: algebraic degree too low (min_deg={min_deg}, required 7)")
        if sac_mean < 0.47 or sac_mean > 0.53 or sac_min < 0.40 or sac_max > 0.60:
            raise SystemExit(f"COUNTERPROOF_FAIL: weak strict SAC (mean={sac_mean:.3f}, min={sac_min:.3f}, max={sac_max:.3f})")

    print(f"COUNTERPROOF_OK nl={nl} du={du} fixed={fixed} opp_fixed={opp_fixed} min_deg={min_deg} sac_mean={sac_mean:.4f} score={score}")


if __name__ == "__main__":
    main()
