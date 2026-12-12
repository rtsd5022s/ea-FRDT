# fw_u128 / fw_u256 — the hand-rolled wide-integer layer

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.

## 1. Why it exists

IEEE 754-2008 decimal128 (BID) stores a coefficient of up to 34 decimal digits — about 113 bits. Multiplying two such coefficients produces a 226-bit intermediate, and binary128 needs 112×112 → 224 bits. C23 has no integer type wider than `uint64_t`, and the project's rule is **standard C only, no compiler extensions**: no `__int128`, no `_BitInt(256)` (optional in C23, not available in every target), no third-party bignum.

So the two widths the engines actually need are hand-written:

| Type | Words | Used by |
|---|---|---|
| `fw_u128` | `uint64_t w[2]` | step counter, x87 mantissa product, dec32/dec64 exact product |
| `fw_u256` | `uint64_t w[4]` | binary128 mantissa product, dec128 coefficient packing and digit counting |

Word order is little-endian: `w[0]` is least significant.

```c
typedef struct { uint64_t w[2]; } fw_u128;
typedef struct { uint64_t w[4]; } fw_u256;
```

Both are plain value types — no pointers, no heap, no ownership rules. They are passed by pointer to mutators and by value when returned, exactly like the rest of the codebase.

## 2. API

Everything is a prefixed C function; there are no operators, no templates, no overloads.

```c
/* fw_u128 */
void     fw_u128_zero(fw_u128 *v);
fw_u128  fw_u128_from_u64(uint64_t v);
void     fw_u128_add_small(fw_u128 *v, uint64_t add);
void     fw_u128_add(fw_u128 *a, const fw_u128 *b);
void     fw_u128_inc(fw_u128 *v);
uint64_t fw_u128_mul_small(fw_u128 *v, uint64_t m);   /* returns carry out */
uint64_t fw_u128_div10(fw_u128 *v);                   /* returns remainder */
uint64_t fw_u128_div_small(fw_u128 *v, uint64_t d);   /* returns remainder */
int      fw_u128_cmp(const fw_u128 *a, const fw_u128 *b);  /* -1 / 0 / 1 */
bool     fw_u128_is_zero(const fw_u128 *v);
bool     fw_u128_ge_u64(const fw_u128 *v, uint64_t x);
fw_u128  fw_u128_shr(const fw_u128 *v, int n);
fw_u128  fw_u128_shl(const fw_u128 *v, int n);
int      fw_u128_bit_length(const fw_u128 *v);
void     fw_u128_to_dec(const fw_u128 *v, char *out, size_t cap);
void     fw_u128_to_hex(const fw_u128 *v, char *out, size_t cap);
fw_u128  fw_u128_mul64(uint64_t a, uint64_t b);       /* 64x64 -> 128, exact */
fw_u128  fw_u128_mul(const fw_u128 *a, const fw_u128 *b);   /* low 128 bits */
```

`fw_u256` mirrors it (`fw_u256_zero/from_u64/add_small/inc/mul_small/div10/div10_full/cmp/is_zero/ge_u64/shr/shl/bit_length/to_dec/from_dec_str/lo`) and adds:

```c
fw_u256  fw_u256_mul128(uint64_t a_lo, uint64_t a_hi, uint64_t b_lo, uint64_t b_hi);
fw_u256  fw_u256_mul(const fw_u256 *a, const fw_u256 *b);   /* full 256 bits */
```

`fw_u256_div10_full` returns both the quotient (in place) and the remainder (out-parameter); `fw_u256_from_dec_str` parses a decimal string up to 34 digits.

## 3. How the multiplies work

### 3.1 64×64 → 128 without `__int128`

`fw_u128_mul64` splits both operands into 32-bit halves and uses four `uint32 × uint32 → uint64` products (`p0..p3`), then folds the middle column:

```c
uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFu) + (p2 & 0xFFFFFFFFu);
r.w[0] = (p0 & 0xFFFFFFFFu) | (mid << 32);
r.w[1] = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
```

`mid` cannot overflow: its three addends each stay below 2^33 and the sum stays below 2^34. On x86-64 the compiler recognises the pattern and emits `mul`/`mulx`; the 32-bit split is what keeps the source portable and inspectable.

### 3.2 128×128 → 256

`fw_u256_mul128` is the classic 2×2 schoolbook over the two 64-bit limbs:

```
t00 = mul64(a_lo,b_lo)   t01 = mul64(a_lo,b_hi)
t10 = mul64(a_hi,b_lo)   t11 = mul64(a_hi,b_hi)
w0 = t00.lo
w1 = t00.hi + t01.lo + t10.lo              (carry propagated)
w2 = t11.lo + t01.hi + t10.hi + carry
w3 = t11.hi + carry
```

The carries are folded by `u256_add_at`, which adds a 64-bit word at a given index and propagates **all the way up**. That helper exists because an earlier version compared only the local sum and lost a carry whenever two adds in a row wrapped — the exact bug that produced a 1-ulp offset in binary128 and a corrupted dec128 payload before it was fixed.

### 3.3 Full 4×4 product

`fw_u256_mul` loops over limb pairs (`i`, `j`), computing `mul64(a.w[i], b.w[j])` and folding it into result words `i+j` and `i+j+1`. The carry is accumulated as

```c
uint64_t t = r.w[k] + plo;
uint64_t c1 = (t < plo);
uint64_t s = t + carry;
uint64_t c2 = (s < carry);
carry_next += c1 + c2;       /* two conditions, not their sum as a flag */
```

Splitting the addition into two steps with two separate overflow tests is deliberate: `r + plo` and `t + carry` can each wrap independently, and a single "sum of flags" formulation returns 2 instead of 1 when both wrap — which is how the binary128 bug survived an earlier review.

### 3.4 Division

There is no general division. The engines only need:
- divide by 10 (`fw_u256_div10`), implemented as a high-to-low short division using `fw_u128_div_small` on each word;
- divide by a small constant (`fw_u128_div_small`), used by dec32/dec64 normalization.

That is enough for decimal digit counting, exponent adjustment and decimal rendering, and it keeps the layer small enough to audit.

## 4. Usage

```c
#include "fw.h"

fw_u256 c;
fw_u256_from_dec_str(&c, "1234567890123456789012345678901234");
fw_u256 m = fw_u256_mul_small(&c, 102);     /* x1.02 in coefficient terms */
char buf[48];
fw_u256_to_dec(&c, buf, sizeof(buf));
```

Inside the engines the layer is used only where the width is genuinely needed: `q128_mul` (224-bit product), `bigdec_pack` (33 digits → `u256`), `dec_mul` (`fw_u128_mul64`), `x87_mul` (`fw_u128_mul64`) and the step counter (`fw_u128`). DPD never touches it — DPD is a decimal digit array with per-digit carry.

## 5. Verification

The layer has no separate test binary any more. It is covered by the CLI self-test:

```
ea-FRDT 0 --self-test      →  checks=1017  FAILS=0
```

Cases include `mul64` against textbook values, `mul128` carry chains that previously failed, `div10` remainders over full-range words, `to_dec`/`from_dec_str` round-trips, `bit_length` boundaries and zero handling. On top of that, the dump parity tests compare 199-record payloads against an exact Python model for binary128 and decimal128, which exercises the multiplies through a completely different code path.

## 6. Limits

- **Unsigned only.** Signs live in the format layer (BID top bit, binary sign bit), never in the integer.
- **No generic add of two `fw_u256` values.** Only `add_small`, `inc` and the internal `u256_add_at` carry-propagating add exist; that is all the engines asked for.
- **4×4 schoolbook, not Karatsuba.** At 256 bits Karatsuba's extra additions cost more than the saved multiply; revisit only if a wider type is ever needed.
- **No `__int128` fallback.** Not even behind `#ifdef`: the "no extension" rule is what keeps the arithmetic identical across GCC and Clang.
