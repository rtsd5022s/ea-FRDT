"""Exact-model oracle for the dec128 payload: 34-significant-digit decimal RNE.

Value model: value = coeff * 10**(e), coeff is a 34-digit integer after rounding.
Each step multiplies two such values exactly (integer product) and re-rounds to
34 significant digits with round-half-to-even, then the coefficient is right
padded and packed like the codec does.
"""

import sys
from pathlib import Path

BIAS = 6176
DIGITS = 34


def round_sig(coeff: int, extra: int) -> tuple[int, int]:
    """Round coeff/10**extra to DIGITS significant digits, RNE. Returns (coeff', extra_left)."""
    if extra <= 0:
        return coeff, 0
    div = 10**extra
    q, r = divmod(coeff, div)
    half = div // 2
    if r > half or (r == half and (q & 1)):
        q += 1
    return q, 0


def normalize(coeff: int, e: int) -> tuple[int, int]:
    """Keep coeff at DIGITS significant digits, folding the shift into e."""
    n = len(str(coeff))
    if n > DIGITS:
        q, _ = divmod(coeff, 10 ** (n - DIGITS))
        # not used: exact path rounds with remainder instead
        raise AssertionError
    if n < DIGITS:
        pad = DIGITS - n
        return coeff * 10**pad, e - pad
    return coeff, e


def step(c1: int, e1: int, c2: int, e2: int) -> tuple[int, int]:
    p = c1 * c2
    e = e1 + e2
    n = len(str(p))
    if n > DIGITS:
        drop = n - DIGITS
        div = 10**drop
        q, r = divmod(p, div)
        half = div // 2
        if r > half or (r == half and (q & 1)):
            q += 1
        if len(str(q)) > DIGITS:
            q //= 10
            e += 1
        e += drop
        p = q
    return normalize(p, e)


def pack(coeff: int, e: int) -> bytes:
    s = str(coeff)
    assert len(s) == DIGITS, s
    msd = int(s[0])
    rest = int(s[1:])
    exp_enc = e + DIGITS - 1 + BIAS
    combo = ((exp_enc >> 12) << 3) | msd
    bits = (combo << 122) | ((exp_enc & 0xFFF) << 110) | rest
    return bits.to_bytes(16, "little")


def decode(rec: bytes) -> tuple[int, int]:
    """digit-split BID: sign(1) | combo(5) | exp_cont(12) | low-33-digit binary(110).
    For msd >= 8 the combo reads'11' + expMSB(2) + (msd == 9)."""
    bits = int.from_bytes(rec, "little")
    combo = (bits >> 122) & 0x1F
    if (combo >> 3) == 3:
        msd = 8 + (combo & 0x1)
        exp_msb = (combo >> 1) & 0x3
    else:
        msd = combo & 0x7
        exp_msb = combo >> 3
    cont = (bits >> 110) & 0xFFF
    coeff = msd * 10**33 + (bits & ((1 << 110) - 1))
    exp_enc = (exp_msb << 12) | cont
    return exp_enc - BIAS, coeff


def main(path: str, steps: int = 199) -> int:
    payload = Path(path).read_bytes()[256:]
    c1, e1 = 102, -2  # 1.02
    c1, e1 = normalize(c1, e1)
    c2, e2 = normalize(102, -2)  # factor 1.02
    bad = 0
    for i in range(steps):
        if i:
            c1, e1 = step(c1, e1, c2, e2)
        got_e, got_c = decode(payload[16 * i : 16 * i + 16])
        if (got_e, got_c) != (e1, c1):
            bad += 1
            if bad <= 5:
                print(f"rec {i:3d}: got e={got_e} c={got_c}")
                print(f"         want e={e1} c={c1}   delta={got_c - c1}")
    print(f"records={steps} mismatched_records={bad}")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "tests/tmp/pay_dec128_new.bin"))
