# 并发模式（`-m all` 多线程）

> **状态（2026-10）：** 本仓库为纯 C23 实现——12 个 C 翻译单元，无 C++ 源码、无 C++ 运行时。旧 C++23 树归档于 `backup/`，不参与构建。构建方式、文件布局与库用法见根 `README.md`、`CHANGELOG.md`、`libeafrdt/README.md`。

## 并发模式是什么

执行单元是**「一个格式 + 一个线程」**：每个 worker 只认一个格式、只跑它那一条链，单线程推进，和单格式模式里的那一次遍历逐位等价。多个格式是**并行**推进的，不会串成一条链在一个线程里依次走——所以墙钟由最慢的那条链决定，而不是所有格式步数之和。

默认每格式 1 个 worker，因此默认形态就是「单格式单线程 × 13 并行」；`-j` 只是把某个格式的 worker 数调大，让同一个格式有多条独立链同时跑（步数按格式求和）。

```
ea-FRDT 0 -m all                 # 默认 13 格式链，13 个单线程 worker
ea-FRDT 0 -m all --only f32,dec32 -j 1,3
ea-FRDT 0 -m all -l 3 -q --json
```

## 默认链（17 选 13）

`src/main.c` 的 `default_chain()` 使用固定顺序：

```
0 FP4, 1 FP6, 2 FP8-E4M3, 3 FP8-E5M2, 4 FP16, 5 BF16, 6 TF32,
7 FP32, 8 Dec32, 10 FP64, 11 Dec64, 13 x87, 14 FP128
```

它故意跳过 DPD32（9）、DPD64（12）、Dec128（15）、DPD128（16）——三条最慢的十进制路径加上最重的 BID 格式。`--only` 接受逗号分隔的令牌列表，按给定顺序**整体替换**链：

```
ea-FRDT 0 -m all --only dpd32,dpd64,dpd128,f32
```

未知令牌以退出码 2 中止、stdout 为空。别名（`fp8-e4m3`、`e4m3`、`decimal32`、`dpd-dec64` 等）与单格式模式走同一张注册表。

## 每格式线程数：`-j/--jobs`

`-j` 指定**每种格式**的 worker 数，按链顺序对应，上限为逻辑核数：

| 写法 | 链 `f32,dec32` 的实际 worker |
|---|---|
| （缺省） | 1, 1 |
| `-j 3` | 3, 1 |
| `-j 1,3` | 1, 3 |
| `-j 0` | 1, 1（非正值按 1 处理） |

同格式的多个 worker 跑的是**同一条确定性遍历**，所以步数一致，行里显示的是求和——也就是真正做了多少工作：

```
ea-FRDT 0 -m all --only dpd64 -j 1 --json   → "steps":44767,  "workers":[1]
ea-FRDT 0 -m all --only dpd64 -j 2 --json   → "steps":89534,  "workers":[2]
```

因此 `-j` 是衡量同一算法在多核上的扩展性，不是让某一次遍历更快结束。

## worker 状态

```c
typedef struct {
    const fw_fmt *f;
    fw_val start, fac;      /* 按值拷贝 */
    fw_step_mode sm;
    double delay_ms;
    bool live;
    int slot;               /* 对应表格第几行 */
    fw_result res;          /* 288 字节，单一写者 */
} worker_arg;
```

`args[]` 是 `calloc` 出来的 `sum(jobs)` 个条目，每个线程拿到自己那个条目的指针。worker 之间什么都不共享：没有计数器、没有字符串缓冲、没有输出句柄。所以这个模式里没有互斥量、没有原子量、也没有缓存行对齐的 slot —— 最便宜的同步就是不共享。

进程级的进度镜像 `g_result` 在整个运行期间关闭（`g_progress_mirror = false`）：N 个线程时它没有唯一属主，所以没有 worker 去渲染或写它。进度渲染只发生在单格式的 live 模式。

所有 worker `fw_thread_join` 之后，主线程按行汇总：

- `steps` = 该格式所有 worker 之和（u128 加法，不会溢出）；
- `elapsed_ms` = 其中单次遍历的最大耗时；
- `reason` 与 `final_value` = 取步数最多的那个 worker。

## 循环：`-l N`

`-l N` 把**整条链**顺序重复 N 遍；每遍重新起线程，行里的步数累加：

```
ea-FRDT 0 -m all --only f32 -l 3 -q --json  → "steps":13443   （3 × 4481）
```

`-l -1`（无限）在该模式**被拒绝**，退出码 2：这里没有可中断的监视循环，而每次 walk 的超时是各自从头算的，于是无限链永远停不下来。要长时间压测请用有限的 `-l N`，或改用单格式模式配 `-t`。

每起一个线程约 0.17 ms：对重格式可忽略，对 16 步的格式则是主要成本。不要用 `-l` 去"测"fp4。

## 超时

`-t/--timeout` 与 `--max-seconds` 在每次 walk 开始时读取一次（`wall_cap_seconds()`）：到点即以 `timeout` 结束那次 walk。由于每一遍都新建 walk，上限是**逐遍**生效，而不是约束整个 `-l N`。

## 警告与确认门

重链在启动前会往 stderr 打警告：

- 二级红色 `[!!!]`——链含 DPD32/64/128 或 Dec128（纯软件十进制运算）；
- 一级黄色 `[!]`——倍率小于 `1e-10`（步数可能极大）。

在**交互终端**（stdin 是 TTY）且未给 `-y` 时，程序最多等 10 秒要你按 `y`：

```
10 秒内按 y 继续，其他键或超时取消
```

其他键、或什么都不按，会打印 `已取消` 并以退出码 **1** 结束，一个 worker 都不会起。`-y/--yes` 跳过提问，`-q/--quiet` 同样跳过；当 stdin 是管道或文件（CI、`|`、`< /dev/null`）时该门自动失效，脚本不会被卡住。警告本身不受 `-q` 影响——它留在 stderr，stdout 保持机器可读。

## 本模式拒绝的选项

| 选项 | 原因 |
|---|---|
| `--boost` / `--preset iron` | 进程级调度调整属于单格式运行 |
| `--dump-events <jsonl>` | 一条事件流无法承载 N 条交织的遍历 |
| `--dump-raw` | 各格式记录宽度不同；文件会被丢弃并给出提示 |
| `-l -1` | 没有可中断的监视器 |

## 绑核

`--pin <base>` 在本模式是**逐线程**的：链上第 t 个 worker 绑定到逻辑核 `(base + t) % 逻辑核数`，由 worker 自己调用 `fw_set_thread_affinity`，退出前 `fw_restore_thread_scheduling` 铺回全掩码。`<base>` 越界直接报错（exit 2）。Windows 走 `SetThreadAffinityMask`，Linux 走 `pthread_setaffinity_np`；绑不上不报错，实时块的核号会带 `*` 暴露这一点。默认不绑核——worker 数往往多于核数，一刀切绑核会让结果依赖机器；只有在「一核一 worker、想排除迁移噪声」时才建议开。

`--boost` 与 `--preset iron` 仍然拒绝：N 个 worker 同时提到 `THREAD_PRIORITY_TIME_CRITICAL` 会把整机 UI 线程挤掉，这个风险不该由一个批量开关替用户承担。

`--dump <file>` 允许但只写 256 字节 schema v2 头部（记录数 0），并附一条提示：不同宽度的记录无法在同一流里交织。需要记录级 dump 请用单格式模式。

所有拒绝都发生在起线程之前，写 stderr、退出码 2、stdout 为空。

## 输出

人类可读表格（默认），每格式一行，末尾是 `total` 合计行与墙钟脚注：

```
== -m all 并发遍历 ==
format     engine                steps  elapsed_ms    steps/s  reason         final_value
FP32       FK_BIN                  630    1000.926        629  timeout        261.880500e3
Dec32[BID] FK_DEC                  637    1000.922        636  timeout        300.823100e+3
total      -                     1,267    1005.865      1.3 K  -              -
墙钟 1.006 s · 合计 1,267 步 · 1.00 worker/格式 · 循环 1 轮
```

步数按千分位分组；`elapsed_ms` 是该格式所有 worker 里最长的一条链，`steps/s` 由该格式步数除以其耗时现算；合计行是各格式步数之和与进程墙钟，脚注再给 worker/格式比与循环轮数。`-q` 时整表省略（`--json` 同样不出表）。

标题、`== -m all 并发遍历 ==` 段头在起线程**之前**打印，随后是一行「已启动 N 个 worker；实时块每 X ms 刷新一次，每线程一行」；带 `--pin` 时再多一行绑核映射说明。

`stdout` 是终端时，起线程后立刻进入实时块：**每个线程一行**（不是每个格式一行），用 ANSI 光标上移 + `\r\033[K` 原地重绘，间隔取 `-r/--refresh`（默认 1000 ms）：

```
[              15] FP16        w1/2 c02 = 1.335938e0                 288.378 ms          52 steps/s
[              15] FP16        w2/2 c03 = 1.335938e0                 286.914 ms          52 steps/s
[           2,047] Dec32[BID]  w1/1 c04 = 300.823100e+3              1.002 s             636 steps/s
```

字段依次是：该线程的步数（千分位）、格式名、`wK/N`（该格式第 K 个 worker，共 N 个）、实际运行的逻辑核、`=` 后的当前值（`--showbits` 时追加位串）、该线程的耗时、该线程的步率；给出 `-t/--timeout` 时末尾再跟 `已耗时 / 上限  百分比`。步数未知，所以没有单格式那种 `已走/总量` 和百分比进度。

核号来自 worker 自己观察到的实际 CPU（`GetCurrentProcessorNumber` / `sched_getcpu`），不是把 `--pin` 的参数抄一遍：带 `--pin <base>` 时显示目标核 `base+t`（t 为线程序号，按逻辑核数回绕），若该次观测到的核与目标不一致，核号后加 `*`（刚启动、迁移尚未生效，或绑核被系统拒绝）。无 `--pin` 时只显示观测到的核。

实时块高度受终端行数限制（`fw_screen_rows()` 探测，预留 6 行）：线程数超过可用行数时只画前 `行数-7` 行，末行改为 `… 另有 N 个线程未显示（终端高 M 行；结束表格按格式汇总）`。这样块永远不会折行或滚动，光标上移的行数始终正确。

全部遍历结束后实时块被擦除，表格在原来的位置补打（表头 + 各行 + 合计行 + 脚注）。`stdout` 被重定向（管道、文件、CI 日志）时实时块关闭，改为「表头先打、结果后补」，提示行会写明 `stdout 不是终端，实时块关闭`，输出里不含任何光标控制序列。`-q` 时整块与整表都不出现（`--json` 同样不出表）。

实时块的开关可以显式覆盖：`EAFRDT_LIVE=1` 在管道里也画块（便于测试块内容），`EAFRDT_LIVE=0` 在终端里也关掉它（便于录屏或粘贴干净输出）。`--json` 与 `-q` 下该变量无效。

`--json`（机器可读，单行，不出表格）：

```json
{"tool":"ea-FRDT","version":"1.0.6","mode":"all","wall_ms":7.227,
 "system":{"hardware_threads":8,"physical_threads":4,"hires_timer":true,
           "affinity":true,"compiler":"gcc","c_std":"c23","cpu":"..."},
 "total_steps":15776,"overall_rate":2182538.4,
 "formats":[{"format":"FP32","steps":4481,"reason":"overflow","elapsed_ms":0.547}, ...],
 "workers":[1,1,1]}
```

`overall_rate` = `total_steps / wall`；`workers` 是 `-j` 经核数封顶后的实际值。

## 怎么读这些数

- **wall** 由最慢那一行决定：多加格式几乎不花时间，而给最慢的格式加 worker 才真正省时间。
- **每行 `elapsed_ms`** 是一次 walk 的耗时，不是墙钟——与 `wall` 对比可以看出并发重叠程度。
- 超线程共享执行单元：4 核 8 线程机器上 `-j 2` 大致给出 `-j 1` 的 1.5–2 倍步数，并不保证 2 倍。
- 工具不报 GFLOPS，也不测 FPU：除起点那一次转换外，所有格式都是整数算术。
- 后台负载、热降频、调度器都会让这些数字移动；结构性的结论（哪种格式最慢）不会。

## 退出码

| 码 | 含义 |
|---|---|
| 0 | 所有遍历结束，表格/JSON 已写出 |
| 1 | 在确认门处 `cancelled` |
| 2 | 选项组合非法或格式未知 |
