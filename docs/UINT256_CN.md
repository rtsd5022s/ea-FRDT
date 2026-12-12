# fw_u128 / fw_u256 —— 自研宽整数层

> **状态（2026-10）：** 本仓库为纯 C23 实现——12 个 C 翻译单元，无 C++ 源码、无 C++ 运行时。旧 C++23 树归档于 `backup/`，不参与构建。构建方式、文件布局与库用法见根 `README.md`、`CHANGELOG.md`、`libeafrdt/README.md`。

## 一、为什么要自己写

IEEE 754-2008 decimal128（BID）的系数最多 34 个十进制位，约 113 位。两个这样的系数相乘得到 226 位中间结果；binary128 需要 112×112 → 224 位。C23 标准里最宽的无符号整数是 `uint64_t`，而本项目规定**只用标准 C，不用编译器扩展**：不用 `__int128`，不用 `_BitInt(256)`（C23 里的可选特性，并非每个目标都提供），也不引第三方大整数库。

所以引擎真正需要的两个宽度只能自己写：

| 类型 | 字数 | 使用者 |
|---|---|---|
| `fw_u128` | `uint64_t w[2]` | 步数计数器、x87 尾数积、dec32/dec64 精确积 |
| `fw_u256` | `uint64_t w[4]` | binary128 尾数积、dec128 系数打包与位数统计 |

字序为小端：`w[0]` 是最低有效字。

```c
typedef struct { uint64_t w[2]; } fw_u128;
typedef struct { uint64_t w[4]; } fw_u256;
```

两者都是普通值类型——没有指针、没有堆、没有所有权规则。修改走指针，返回走值，与代码库其余部分一致。

## 二、API

全部是带前缀的 C 函数：没有运算符重载、没有模板、没有重载。

```c
/* fw_u128 */
void     fw_u128_zero(fw_u128 *v);
fw_u128  fw_u128_from_u64(uint64_t v);
void     fw_u128_add_small(fw_u128 *v, uint64_t add);
void     fw_u128_add(fw_u128 *a, const fw_u128 *b);
void     fw_u128_inc(fw_u128 *v);
uint64_t fw_u128_mul_small(fw_u128 *v, uint64_t m);   /* 返回溢出的进位 */
uint64_t fw_u128_div10(fw_u128 *v);                   /* 返回余数 */
uint64_t fw_u128_div_small(fw_u128 *v, uint64_t d);   /* 返回余数 */
int      fw_u128_cmp(const fw_u128 *a, const fw_u128 *b);  /* -1 / 0 / 1 */
bool     fw_u128_is_zero(const fw_u128 *v);
bool     fw_u128_ge_u64(const fw_u128 *v, uint64_t x);
fw_u128  fw_u128_shr(const fw_u128 *v, int n);
fw_u128  fw_u128_shl(const fw_u128 *v, int n);
int      fw_u128_bit_length(const fw_u128 *v);
void     fw_u128_to_dec(const fw_u128 *v, char *out, size_t cap);
void     fw_u128_to_hex(const fw_u128 *v, char *out, size_t cap);
fw_u128  fw_u128_mul64(uint64_t a, uint64_t b);       /* 64x64 -> 128，精确 */
fw_u128  fw_u128_mul(const fw_u128 *a, const fw_u128 *b);   /* 取低 128 位 */
```

`fw_u256` 与之一一对应（`fw_u256_zero/from_u64/add_small/inc/mul_small/div10/div10_full/cmp/is_zero/ge_u64/shr/shl/bit_length/to_dec/from_dec_str/lo`），另外多两个：

```c
fw_u256  fw_u256_mul128(uint64_t a_lo, uint64_t a_hi, uint64_t b_lo, uint64_t b_hi);
fw_u256  fw_u256_mul(const fw_u256 *a, const fw_u256 *b);   /* 完整 256 位 */
```

`fw_u256_div10_full` 同时给出商（原地写回）与余数（出参）；`fw_u256_from_dec_str` 解析至多 34 位的十进制串。

## 三、乘法怎么做的

### 3.1 不用 `__int128` 的 64×64 → 128

`fw_u128_mul64` 把两个操作数拆成 32 位半字，用四次 `uint32 × uint32 → uint64`（`p0..p3`），再把中间列折叠：

```c
uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFu) + (p2 & 0xFFFFFFFFu);
r.w[0] = (p0 & 0xFFFFFFFFu) | (mid << 32);
r.w[1] = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
```

`mid` 不会溢出：三个加数各自小于 2^33，和小于 2^34。在 x86-64 上编译器能识别这个模式并生成 `mul`/`mulx`；而 32 位拆分让源码保持可移植、可逐位检查。

### 3.2 128×128 → 256

`fw_u256_mul128` 是两个 64 位分肢上的经典 2×2 schoolbook：

```
t00 = mul64(a_lo,b_lo)   t01 = mul64(a_lo,b_hi)
t10 = mul64(a_hi,b_lo)   t11 = mul64(a_hi,b_hi)
w0 = t00.lo
w1 = t00.hi + t01.lo + t10.lo              （进位向上传）
w2 = t11.lo + t01.hi + t10.hi + carry
w3 = t11.hi + carry
```

进位由 `u256_add_at` 折叠：在指定下标加一个 64 位字，并**一路向上传播**。这个辅助函数是必需的——早先的版本只比较局部和，连续两次加法回绕时会丢进位，正是那个缺陷让 binary128 出现 1 ulp 偏移、dec128 载荷被写坏。

### 3.3 完整 4×4 乘积

`fw_u256_mul` 对分肢对 `(i, j)` 循环，先算 `mul64(a.w[i], b.w[j])`，再折进结果的 `i+j` 与 `i+j+1` 两个字。进位这样累加：

```c
uint64_t t = r.w[k] + plo;
uint64_t c1 = (t < plo);
uint64_t s = t + carry;
uint64_t c2 = (s < carry);
carry_next += c1 + c2;       /* 两个条件，而不是把标志位相加 */
```

把一次加法拆成两段、用两个独立回绕判断，是刻意的：`r + plo` 与 `t + carry` 可能各自回绕，而"标志位相加"的写法在两次都回绕时会得出 2 而不是 1——binary128 的那个缺陷就是这样躲过一次复查的。

### 3.4 除法

没有通用除法。引擎只需要两种：
- 除以 10（`fw_u256_div10`）：从高到低做短除，每个字用 `fw_u128_div_small`；
- 除以小常数（`fw_u128_div_small`）：dec32/dec64 规整时用。

这足够做十进制位数统计、指数调整与十进制渲染，也让这一层小到可以逐行审阅。

## 四、用法

```c
#include "fw.h"

fw_u256 c;
fw_u256_from_dec_str(&c, "1234567890123456789012345678901234");
fw_u256 m = fw_u256_mul_small(&c, 102);     /* 系数意义上乘 1.02 */
char buf[48];
fw_u256_to_dec(&c, buf, sizeof(buf));
```

在引擎里，这一层只在真正需要宽度的地方出现：`q128_mul`（224 位积）、`bigdec_pack`（33 位 → `u256`）、`dec_mul`（`fw_u128_mul64`）、`x87_mul`（`fw_u128_mul64`）以及步数计数器（`fw_u128`）。DPD 完全不碰它——DPD 是十进制数字数组，逐位进位。

## 五、验证

这一层已经没有独立测试程序，改由 CLI 自检覆盖：

```
ea-FRDT 0 --self-test      →  checks=1017  FAILS=0
```

用例包括 `mul64` 对照教科书值、曾经失败的 `mul128` 进位链、全范围字的 `div10` 余数、`to_dec`/`from_dec_str` 往返、`bit_length` 边界与零值处理。在此之上，dump 对拍把 199 条记录与精确 Python 模型逐字节比较（binary128 与 decimal128），等于用另一条完全独立的路径再验证一次乘法。

## 六、限制

- **只有无符号。** 符号在格式层（BID 最高位、二进制的符号位），从不在整数里。
- **没有两个 `fw_u256` 的通用加法。** 只有 `add_small`、`inc` 和内部进位传播加法 `u256_add_at`，这正是引擎要的全部。
- **4×4 schoolbook，不做 Karatsuba。** 256 位规模下 Karatsuba 多出来的加法比省下的乘法更贵；除非将来需要更宽的类型，不再改动。
- **没有 `__int128` 回退路径。** 连 `#ifdef` 都不留：不用扩展这条规则，是 GCC 与 Clang 上算术行为完全一致的前提。
