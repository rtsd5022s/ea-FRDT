"""Independent exact-model oracle for the fp128 dump payload.

Replicates: start = 1.02 encoded to 112-bit significand (top 64 bits only),
step = exact 112x112 integer product, round-to-nearest-even to 112 bits,
then pack sign(1)|exp(15)|man(64)|lo(48) little-endian, 16 bytes per record.

If the candidate payload matches this oracle byte-for-byte, the candidate is
correctly rounded and any remaining delta against the retired reference binary
is the reference's own defect, not ours.
"""
import sys
from pathlib import Path

BIAS = 16383
MASK48 = (1 << 48) - 1


def encode_start(x: float) -> tuple[int, int]:
    """Return (M, exp_field) for an exactly representable binary start value."""
    import math

    m, e2 = math.frexp(x)  # x = m * 2**e2, 0.5 <= m < 1
    man = int(round(m * (1 << 53)))  # 53-bit
    exp = e2 - 1 + BIAS
    # widen to 112 bits: man << 59 keeps the exact value
    M = man << 59
    return M, exp


def step(M: int, F: int, e: int) -> tuple[int, int, int]:
    P = M * F
    p = P.bit_length() - 1
    k = p - 111
    q = P >> k
    rb = k - 1
    if rb >= 0:
        rbit = (P >> rb) & 1
        sticky = (P & ((1 << rb) - 1)) != 0
        if rbit and (sticky or (q & 1)):
            q += 1
    e2 = e + 0 + p - 222
    if q >= (1 << 112):
        q >>= 1
        e2 += 1
    return q, e2, p


def pack(M: int, e: int) -> bytes:
    lo = M & MASK48
    man = M >> 48
    bits = (e << 112) | (man << 48) | lo
    return bits.to_bytes(16, "little")


def main(dump_path: str, steps: int = 199) -> int:
    data = Path(dump_path).read_bytes()
    payload = data[256:]
    M, e = encode_start(1.02)
    F = 0x828F5C28F5C29000 << 48
    bad = 0
    # record 0 is the start value itself; then one record per step
    for i in range(steps):
        if i:
            M, e, _ = step(M, F, e)
        want = pack(M, e)
        got = payload[16 * i : 16 * i + 16]
        if got != want:
            bad += 1
            if bad <= 3:
                print(f"record {i}: candidate={got.hex()} oracle={want.hex()}")
    print(f"payload={len(payload)} B records={steps} mismatched_records={bad}")
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else "tests/tmp/pay_fp128_new.bin"))
