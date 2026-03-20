# emucache

一个用于复习《计算机组成原理》的 C++ Cache 模拟实验程序。  
支持常见缓存参数和策略组合，适合做命中率对比实验。

## 支持特性

- 可配置容量、块大小、相联度
- 替换策略：`LRU` / `FIFO` / `Random`
- 写命中策略：`Write-Back` / `Write-Through`
- 写失效策略：`Write-Allocate` / `No-Write-Allocate`
- 从 trace 文件读取访存序列（`R/W 地址`）
- 输出关键统计：命中率、读写命中率、主存读写次数、写回次数

## 构建

```bash
cmake --preset emucache-preset
cmake --build --preset emucache-preset
```

## 运行

### 1) 使用内置 trace（不带 `--trace` 参数）

```bash
./out/build/emucache-preset/emucache
```

### 2) 使用自定义 trace

```bash
./out/build/emucache-preset/emucache \
  --cache-size 16384 \
  --block-size 64 \
  --assoc 4 \
  --replacement lru \
  --write-hit wb \
  --write-miss wa \
  --trace traces/sample.trace
```

## 参数说明

- `--cache-size <bytes>`：缓存总容量（默认 `16384`）
- `--block-size <bytes>`：块大小（默认 `64`）
- `--assoc <n>`：相联度，`1` 表示直接映射（默认 `1`）
- `--replacement <lru|fifo|random>`：替换策略（默认 `lru`）
- `--write-hit <wb|wt>`：写命中策略（默认 `wb`）
- `--write-miss <wa|nwa>`：写失效策略（默认 `wa`）
- `--trace <file>`：trace 文件路径
- `--max-access <n>`：只处理 trace 前 `n` 条访问
- `--seed <n>`：`random` 替换策略随机种子（默认 `42`）

## Trace 格式

每行一条访存访问：

```text
R 0x1000
W 4096
```

- 操作：`R/W`（也支持 `read/write/load/store`）
- 地址：支持十进制和十六进制（`0x`）
- 空行和 `#` 开头注释会被忽略

## 推荐实验思路

1. 固定容量，比较 `assoc=1/2/4/8` 对命中率的影响。  
2. 固定容量和相联度，改变 `block-size=16/32/64/128` 观察空间局部性效果。  
3. 在同一 trace 下比较 `lru/fifo/random` 的命中差异。  
4. 比较 `wb+wa` 与 `wt+nwa` 的 `memoryWrites` 和 `writeBacks`，理解写策略开销。
