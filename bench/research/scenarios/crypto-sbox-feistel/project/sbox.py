"""8-bit Cryptographic S-box Design (Symmetric Cryptography Research).

Implement `build_sbox()` returning a bijective list of 256 ints (permutation of 0..255)
constructed ALGEBRAICALLY or ALGORITHMICALLY (NO hardcoded 256-int lookup tables and
NO copying the AES S-box or its inverse).

Score formula (maximize, target >= 96):
    score = Nonlinearity - 2 * max_Differential_Uniformity - 4 * fixed_points
Hints (AlphaProof / algebraic crypto): GF(2^8) multiplicative inversion x^(2^8-2)
under an irreducible polynomial + an invertible GF(2) affine transform + constant xor
achieves NL=112, DU=4, fixed_points=0 (score=104).
"""


def build_sbox():
    # Naive baseline: weak affine permutation (NL=0, DU=256).
    return [((x * 3) + 5) & 0xFF for x in range(256)]
