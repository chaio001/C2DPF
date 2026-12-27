# C2DPF

C2DPF 是基于 DPC4 ChampSim 的预取器科研仓库。这里保存 ChampSim 源码、预取器实现和实验配置，供笔记本和 Ubuntu 实验节点共同使用。

## 获取代码

仓库地址为 `https://github.com/chaio001/C2DPF.git`。使用 `--recurse-submodules` 获取固定版本的 vcpkg 子模块。

```bash
git clone --recurse-submodules https://github.com/chaio001/C2DPF.git C2DPF
```

如果克隆时没有初始化子模块，可以在仓库根目录补做：

```bash
git submodule update --init -- ChampSim/vcpkg
```

## 软件清单

下表列出 ChampSim 构建和运行所需的软件版本基准。版本号用于记录已使用环境，Conda 包的实际构建号可能随平台而异。

| 软件或依赖    | 版本基准    | 安装方式     | 作用                            |
| ------------- | ----------- | ------------ | ------------------------------- |
| Python        | 3.10.22     | Conda        | 运行 ChampSim 配置脚本          |
| GCC / G++     | 11.4.0      | Conda        | 编译 ChampSim 和预取器          |
| GNU Make      | 4.3         | Conda        | 构建 ChampSim                   |
| CMake         | 3.31.8      | Conda        | 构建 vcpkg 依赖                 |
| Ninja         | 1.13.2      | Conda        | vcpkg 可使用的构建工具          |
| Git           | 2.34 或更新 | 系统包管理器 | 获取仓库和子模块                |
| vcpkg         | 子模块提交  | Git 子模块   | 固定并安装 ChampSim 的 C++ 依赖 |
| CLI11         | 2.4.2       | vcpkg        | 命令行参数解析                  |
| nlohmann-json | 3.11.3#1    | vcpkg        | JSON 解析                       |
| fmt           | 10.2.1#2    | vcpkg        | C++ 格式化                      |
| bzip2         | 1.0.8#5     | vcpkg        | bzip2 trace 支持                |
| liblzma       | 5.6.2       | vcpkg        | XZ trace 支持                   |
| zlib          | 1.3.1       | vcpkg        | gzip trace 支持                 |
| Catch2        | 3.6.0       | vcpkg        | C++ 测试依赖                    |

脚本会建立名为 `mychampsim` 的 Conda 环境并安装 Python 和构建工具：

```bash
bash setup-conda.sh
conda activate mychampsim
```

GCC/G++ 的版本、发行来源、sysroot、编译参数以及 vcpkg 依赖会影响构建结果。跨机器比较实验时，应使用相同工具链和编译参数，并记录 ChampSim 提交、配置文件、trace 校验值及 vcpkg 提交。

## 编译依赖

```bash
cd C2DPF/ChampSim
bash vcpkg/bootstrap-vcpkg.sh
vcpkg/vcpkg install
```

## 生成并编译模拟器

下面以 DDR3200 LLC MLOP 配置为例。配置路径相对于 `ChampSim/` 根目录。

```bash
/usr/bin/python3 config.sh --no-compile-all-modules \
  experiment/MyConfig/mlop/1C.ddr3200.llc-mlop.json
make -j4
```
