# 工作原理

> **状态（2026-10）：** 本仓库为纯 C23 实现——12 个 C 翻译单元，无 C++ 源码、无 C++ 运行时。旧 C++23 树归档于 `backup/`，不参与构建。构建方式、文件布局与库用法见根 `README.md`、`CHANGELOG.md`、`libeafrdt/README.md`。

## 一、问题本身

IEEE 754 只规定位型与舍入规则，标准与多数工具都不会告诉你**表示在哪里塌掉**。从 1.0 出发反复乘 1.02，最终只会出现四种结局：

- 溢出到无穷；
- 下溢到零；
- 值不再变化（倍率小于 1 个 ULP）；
- 撞到 2^120 安全计数器。

ea-FRDT 报告的就是塌掉的那一步、那一刻的位型、以及一共做了多少次运算。它不报 GFLOPS，只回答"这个格式在第几步、以什么位型崩掉"。

## 二、一种值类型，一个驱动器

所有格式的值都装在 `fw_val` 里（112 字节）：

```c
typedef struct {
    uint32_t kind, sign, inf;
    int32_t  exp;          /* 二进制指数，或十进制指数 */
    uint64_t man;          /* 尾数 / x87 有效数 / dec32-64 系数 */
    uint64_t lo;           /* q128 的 113 位尾数低 48 位 */
    char     coeff[40];    /* dec128 的十进制数字，NUL 结尾 */
    uint8_t  digits[34];   /* DPD 数字，高位在前 */
    uint8_t  nd;           /* DPD 数字位数 */
} fw_val;
```

各家族共用这一个结构而不是联合体：每个值 112 字节，但引擎里不再有"哪个成员有效"的问题。值按值拷贝，没有任何堆分配。

唯一驱动器是 `src/fw_walk.c` 里的 `fw_walk_format`，一次调用跑完整条遍历：

```
cur = start
loop:
  nxt = fw_val_step(fmt, cur, fac, step_mode)
  steps++
  NaN? -> nan | 无穷? -> overflow | 变零（且 cur 非零）? -> underflow
  与 cur 相等? -> identity 连击，达到 FW_IDENT_LIMIT 即止
  steps >= 2^120? -> safety | 到达固定步数? -> fixed
  写 dump 记录；每 FW_SLOW_UPDATE（256）步渲染一次；读钟/限时/延时
```

`fw_val_step` 按注册表行的 `kind` 分派到 `bin_mul` / `x87_mul` / `q128_mul` / `dec_mul` / `bigdec_mul` / `dpd_mul`；ULP 模式走对应的 `*_ulp`。热路径上没有函数指针、没有 lambda、没有类型擦除——只有对小枚举的 `switch`，各 case 内联。

## 三、17 种格式都在一张表里

`src/fw_fmt.c` 为每种格式保留一行 `fw_fmt`。CLI 令牌与别名、记录宽度、算术参数、渲染宽度全部从这一行读，所以"新增格式"是加一行表格而不是加一个源文件。

| id | 名称 | 字节 | 家族 | 参数 |
|---|---|---|---|---|
| 0 | FP4 | 1 | FK_BIN | E=2 M=1 bias=1 |
| 1 | FP6 | 1 | FK_BIN | E=3 M=2 bias=3 |
| 2 | FP8(E4M3) | 1 | FK_BIN | E=4 M=3 bias=7 |
| 3 | FP8(E5M2) | 1 | FK_BIN | E=5 M=2 bias=15 |
| 4 | FP16 | 2 | FK_BIN | E=5 M=10 bias=15 |
| 5 | BF16 | 2 | FK_BIN | E=8 M=7 bias=127 |
| 6 | TF32 | 4 | FK_BIN | E=8 M=10 bias=127 |
| 7 | FP32 | 4 | FK_BIN | E=8 M=23 bias=127 |
| 8 | Dec32[BID] | 4 | FK_DEC | 7 位，emax=96，bias=101 |
| 9 | DPD32 | 4 | FK_DPD | 7 位，emax=96，bias=101 |
| 10 | FP64 | 8 | FK_BIN | E=11 M=52 bias=1023 |
| 11 | Dec64[BID] | 8 | FK_DEC | 16 位，emax=384，bias=398 |
| 12 | DPD64 | 8 | FK_DPD | 16 位，emax=384，bias=398 |
| 13 | x87 | 16 | FK_X87 | E=15 M=63 bias=16383（无隐含位） |
| 14 | FP128 | 16 | FK_Q128 | E=15 M=112 bias=16383 |
| 15 | Dec128[BID] | 16 | FK_BIGDEC | 34 位，emax=6144，bias=6176 |
| 16 | DPD128 | 16 | FK_DPD | 34 位，emax=6144，bias=6176 |

## 四、二进制格式

**FK_BIN**（fp4 … f64，共十种）。`bin_mul` 把隐含位显式化，对尾数做一次整数乘，再移回 `M+1` 位、检查 guard 与 sticky、半值取偶舍入、归一化、判 `emax`/`emin`，产出无穷或次正规。整条路径里唯一的浮点量是**起点**，经 `bin_from_double` 进来一次。

**FK_X87**（80 位扩展）。64 位有效数显式存储（没有隐含位），15 位指数。`x87_mul` 就是一次 `fw_u128_mul64`（64×64→128），随后归一化、按丢弃位舍入、调指数。全程不用 `long double`——它的位宽与舍入在不同编译器上并不一致。

**FK_Q128**（binary128）。112 位尾数意味着 `q128_mul` 要用 `fw_u256_mul` 得到 224 位积（4×4 分肢，`u256_add_at` 传进位），再用 `fw_u256_bit_length` 找最高位、移到 113 位、把丢弃位全部或起来做 sticky、半值取偶，舍入进位可能顶指数。

## 五、十进制格式

**FK_DEC**（dec32/dec64，BID）。系数在 `man`，指数在 `exp`。`dec_mul` 先算精确的 128 位积（`fw_u128_mul64`），`dec_round` 再按格式位数做**一次**半值取偶舍入（带 sticky），需要时除以 10 并递增指数。

**FK_BIGDEC**（dec128，BID）。系数是 `coeff[40]` 里的十进制串（≤34 位）。`bigdec_mul` 在栈缓冲里做竖式十进制乘法（`dec_str_mul`），随后在 34 位边界做一次舍入，sticky 由剩余数位算出。因为系数是十进制串，归一化时补了多少个零，指数就必须减多少——漏掉这一步是本次重写修掉的两个缺陷之一。

`--dump` 与位型显示时的打包把低 33 位转成 `u256`，输出 `符号 | combo5 | 指数延续 | 110 位系数`；首位数字 ≥ 8 时组合字段改用 `11` + 指数最高位的形态。

**FK_DPD**（dpd32/64/128）。系数是 `uint8_t digits[34]` 加位数。`dpd_mul` 乘的是倍率的整数比值，逐位乘加进位，然后丢掉末尾 `k` 位、对被丢弃的最高位舍入。三个数字经 `dpd_encode3` / `dpd_decode3` 码表压成 10 位。

**启动自检已经没有了。** 1000 个三元组的 declet 往返属于 `ea-FRDT 0 --self-test` 的一部分（输出 `checks=1017 FAILS=0`）；码表若坏，在那里失败，而不是在运行中途。

## 六、宽整数层

`fw_u128`（2 字）与 `fw_u256`（4 字）在 `src/fw_num.c`：64×64→128 用 32 位四分法，128×128→256 与 4×4 schoolbook 用 `u256_add_at` 传进位，除以 10 与小常数，以及十进制转换。不用 `__int128`、不分配堆、不引第三方大整数。算法细节与那个被修复的进位缺陷见 `UINT256_CN.md`。

## 七、动态线程池并发模式

`-m all` 先建链（默认 13/17，`--only` 可改），再把每种格式按 `-j/--jobs` 拆成若干份单线程 walk 任务（缺省 `ALL` = 逻辑核数），按格式顺序放入全局任务队列。池大小 `min(任务总数, 逻辑核数)`，池线程循环以原子计数领取下一个任务，跑完一个立即领取下一个，可跨格式，**没有格式屏障**：

```c
typedef struct all_task {
    const fw_fmt *f;
    fw_val start, fac;
    fw_step_mode sm;
    double delay_ms;
    int fmt_slot;
    fw_result res;     /* 本任务独占 */
    fw_progress prog;  /* 本任务实时进度槽 */
} all_task;
```

- 每个任务拿到自己的 `res` 与 `prog`；池线程只共享原子任务计数，任务完成后由主线程按格式汇总（步数求和，耗时取最大值，原因与末值取步数最多的任务）。
- 实时块为每个池线程显示一行：读该线程当前领取的任务（空闲显示 `--`），表头显示 `线程池 P worker · X/T 完成 · 动态领取格式，无格式屏障`；主线程以 ≤1 ms 切片轮询、每 `-r` ms 重绘一帧，直到全部任务完成。
- `--sleep <system|ms>` 控制任务间休眠（默认 system，数值钳 10..1000 ms）；`--thread-summary` 在表格后追加每线程总汇（JSON 为 `threads` 数组）。
- `-l N` 把整条链按格式顺序重复 N 遍并累加；`-l -1` 在该模式被拒绝，因为这里没有可中断的监视循环。
- `--boost`、`--preset iron`、`--dump-events` 仅单格式可用；`--priority`（进程级六档，`high`/`realtime` 红色稳定性警告）单格式、ALL、pairwise、probe 均可用；`--pin` 单格式与 ALL 都可用（ALL 下默认强绑核，池线程 k 取 `(base+k) % 逻辑核数`，`--pin` 只改 `base`）；ALL 模式的 `--dump` 只写 256 字节头部，因为不同宽度的记录无法在同一条流里交织。
- 进程级进度镜像 `g_result` 在整个运行期间关闭：多个并发任务时它没有唯一属主，所以没有任何线程去渲染或写它。

## 八、输入校验与安全

所有校验都在起线程之前完成，拒绝一律走 stderr、退出码 2、stdout 为空：

- 倍率必须是有限正数；数值起点必须有限；特殊起点（`min-normal`、`max-finite`）与数值起点互斥；
- `--digits` 取 `-1` 或 `0..100`；`--steps` 取 `0..1000000000`；`--loop` 取 `-1` 或 `1..1000000`；`--pin` 必须是存在的核；
- `--only`、`-j`、`-l`、`--sleep`、`--thread-summary` 只对 `-m all` 有效；`--boost`、`--preset iron`、`--dump-events` 只对单格式有效（`--pin` 两者皆可）；
- `--pairwise` 只接受白名单 `dec32,dpd32`、`dec64,dpd64`、`f32,tf32`，且与 all/loop/only/jobs/steps/dump/pin/boost/events 互斥；
- `--probe boundaries` 是独立模式，排斥项同上；
- 未知格式、未知令牌、未知 `--showbits`、未知预设一律报错，不做兜底。

遍历内部还有 `2^120` 步上限（`FW_SAFETY_BITS`，现实运行到不了）与可选的墙钟上限（`-t`、`--max-seconds`、`--preset iron`），每步检查一次。

## 九、双语与颜色

所有用户可见字符串走 `fw_tr("中文", "English")`，由全局 `g_lang` 选择（默认 `zh`，`-lang en` 切换）。ANSI 常量就是普通字符串宏（`C_RST`、`C_BOLD`、`C_DIM`、`C_CYAN`、`C_GREEN`、`C_YELLOW`、`C_RED`、`C_MAGENTA`），定义在使用处（`src/fw_cui.c`、`src/fw_walk.c`）；Windows 下 `fw_console_init` 设代码页 65001 并打开 `ENABLE_VIRTUAL_TERMINAL_PROCESSING`，于是同一套转义序列在 cmd、PowerShell、Windows Terminal 里都能用。

呈现层是一个模块（`fw_cui.c`）：横幅、分节线、键值行、表头/表行、live 行与并发实时块的值文本，以及 `[ERR]` / `[!!!]` 两个 stderr 前缀。任何引擎都不自己打印。`-m all` 的实时块同样只有主线程渲染：worker 只把步数、耗时和当前值文本发布到自己的 `fw_progress` 槽位（`seq` 序号锁保护值文本，`fw_progress_read()` 负责一致读取），主线程按 `-r` 节奏取快照重绘，因此多个 worker 不会把 printf 交错，也无需日志锁。

## 十、验证

- `ea-FRDT 0 --self-test`——1017 项：DPD 三元组往返、u128/u256 算术、打包/解包宽度、渲染冒烟。
- `tests/run_tests.ps1`——端序与裸流 dump、99 条 CLI 契约、与退役 C++ 二进制的 dump 对拍（16/17 逐字节一致）、fp128 与 dec128 的精确模型 oracle，以及安装库并构建外部消费者的打包往返。
- `tests/run_format_matrix.ps1`——17 种格式加 pairwise/probe 模式。
- `build-c23cmake/test_capi.exe`——C ABI 库，包含并发调用者。
