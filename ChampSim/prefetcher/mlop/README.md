# MLOP 在 DPC4 ChampSim 中的独立实现

基于 [Margo Artifact 的 MLOP 模块](https://github.com/jw38176/Margo_Artifact/tree/db0b72933c2019e33c2111dd950577e4141a2fcf/prefetcher/mlop)，沿用上游的 Apache 2.0 许可证。算法出自 Shakerinava 等人的 [Multi-Lookahead Offset Prefetching，DPC3 2019](https://dpc3.compas.cs.stonybrook.edu/pdfs/Multi_lookahead.pdf)。DPC3 原始参赛版部署于 L1D，本目录提供适配 L2C 和 LLC 的实验版本。没有引入 Margo 的控制器或候选回调。

## 使用

在目标缓存的 JSON 配置中指定 `"prefetcher": "mlop"`。配套的 [单核配置](../../MyConfig/mlop/) 从 MyConfig/no 生成，每次仅启用一层 MLOP，按 Artemis 实验口径设置 `"prefetch_activate": "LOAD"`。模块内部沿用上游的触发条件，在 miss 或命中有用预取时更新偏移分数。每个缓存实例独立维护学习状态。

在 ChampSim 根目录重新编译全部 8 个配置（Bash）：

```bash
conda activate mychampsim
cd /home/stu/cyh/MyChampSim/ChampSim
python3 config.sh --no-compile-all-modules --join chain MyConfig/mlop/*.json
make -j4 bin/1C.ddr{0800,1600,3200,4800}.{l2c,llc}-mlop
```

DDR3200 快速检查：

```bash
/home/stu/cyh/MyChampSim/ChampSim/bin/1C.ddr3200.l2c-mlop --warmup-instructions 100000 --simulation-instructions 500000 /data2/stu/Pathfinder_new/ChampSim/gap_spec_traces/champsimtraces/spec06/410.bwaves-s1.trace.gz
/home/stu/cyh/MyChampSim/ChampSim/bin/1C.ddr3200.llc-mlop --warmup-instructions 100000 --simulation-instructions 500000 /data2/stu/Pathfinder_new/ChampSim/gap_spec_traces/champsimtraces/spec06/410.bwaves-s1.trace.gz
```

## 预取层级与统计

保留上游 16 个 lookahead 深度，每 500 次有效分数更新重新选择偏移，选择各深度最高分的偏移并去重。多个偏移可能并列。归一化分数为该深度最高分除以 500。

| 挂载位置 | 分数低于 0.30 | 0.30 ≤ 分数 < 0.40 | 分数 ≥ 0.40 |
|---|---|---|---|
| L2C | 不发出 | 跳过 L2C，目标为 LLC | 填入 L2C |
| LLC | 不发出 | 填入 LLC | 填入 LLC |

上表描述目标层级，实际发射还受页边界、访问图、PQ 和 MSHR 限制。模块通过标准缓存名 `LLC` 识别最后一级。LLC 在选择偏移时合并两个分数档，避免把请求发往内存却跳过 LLC，也避免重复升级同一个目标。如自行重命名 LLC，需同步调整 mlop.cc 中的识别条件。

沿用上游访问图表（AMT）容量规则，每页 64 行时，条目数为缓存行数的 1/4。当前单核配置下，L2C 为 8,192 项，LLC 为 12,288 项。比较两层性能时应考虑存储预算差异。

日志中 `[MLOP] ... ROI issued_local` 和 `issued_next` 分别统计测量阶段成功入队且请求填入本层、跳过本层的预取次数。二者之和应与挂载层的 `PREFETCH ISSUED` 一致。这些计数不表示请求一定完成填充。上游学习轮次统计包含预热。
