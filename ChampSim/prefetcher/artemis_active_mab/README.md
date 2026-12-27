# Artemis Active MAB

单核 LLC 模块。使用与 CPU 同频的 LLC 每周期回调和 get_phase_retired_insts(0) 测量阶段 IPC。四个 learner 在预热和正式测量中始终观察真实 LOAD，在 256 项共享 FIFO 淘汰时更新。掩码只控制候选参与竞争，切换时保留学习状态、FIFO 和已经发出的请求。Q 阈值为 6，带宽对应 degree 为 6、4、2、1。

| 动作 | 允许发射的窗口 |
|---|---|
| 0 | 无 |
| 1 | 0–7 |
| 2 | 8–31 |
| 3 | 32–127 |
| 4 | 128–255 |
| 5 | 0–7 和 8–31 |
| 6 | 四窗口全开 |

动作 5 保留两个独立 learner，动作 6 保留四个。没有 0–255 单窗口 learner。

动态模式预热全开。测量阶段按 LLC LOAD 决策次数划分，包含没有发出预取的决策。当前动作处理完第 800 次 LOAD 后切换，使用实际退休数差分和周期差分，最后不完整的阶段不计奖。第 t 期结束时仅更新第 t−1 期保存的动作和 IPC，再缓存第 t 期反馈。末次完整反馈保留在 pending 中。首轮随机遍历七个动作，第八期重复首个动作等待反馈。收齐首轮反馈后用七个 IPC 的均值归一化奖励，之后每期折扣有效次数并按平均奖励与 UCB 探索项之和选下一动作。延迟记账仍会受到跨期缓存和在途请求的影响。

| 环境变量 | 默认 | 用途 |
|---|---|---|
| ARTEMIS_MAB_EPOCH | 800 | 测量阶段 LLC LOAD 次数 |
| ARTEMIS_MAB_GAMMA | 0.99 | 有效选择次数折扣 |
| ARTEMIS_MAB_EXPLORATION | 0.01 | UCB 探索系数 |
| ARTEMIS_MAB_SEED | 1 | 初始遍历顺序种子 |
| ARTEMIS_MAB_FORCE_ARM | -1 | -1 动态，0 到 6 固定，固定时预热也应用同一动作，统计使用原始 IPC |
| ARTEMIS_MAB_LOG | 0 | 1 输出 ARTEMIS_MAB_EPOCH 逐阶段 JSON |

最终 ARTEMIS_ACTIVE_MAB_STATS 中的 mab 字段保存配置、各动作统计和 degree_selected_actual[选择上限][实际发出数]。completed_by_arm 只计算完整阶段，decisions_by_arm 和 issued_by_arm 包含尾段。

编译四档带宽

    /home/stu/miniconda3/bin/conda run -n mychampsim bash /home/stu/cyh/MyChampSim/ChampSim/prefetcher/artemis_active_mab/build.sh 4

短测依赖已有的 DDR800 artemis_active_4dist 基线二进制。

    python3 /home/stu/cyh/MyChampSim/ChampSim/prefetcher/artemis_active_mab/check.py
