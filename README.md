# Sentinel Engine

一套用 C++20 编写的游戏引擎，附带 3D 机甲战役《余烬防线》、潜入关卡编辑器和两套强化学习实验。可以在同一场战斗中切换敌方 AI，暂停查看小队收到的指令，再用相同种子复盘。

[操作与开发指南](GUIDE.md) · [战术 AI 实验](docs/phase12.md) · [训练脚本](training/tactics.md) · [测试记录](docs/phase12-ctest.csv) · [版本下载](https://github.com/dk1-re/SentinelEngine/releases)

![《余烬防线》战术试炼，右侧展示敌方小队的决策与指令记录](docs/tactics/command.png)

## 试玩一次防守战

Windows x64 需要支持 OpenGL 3.3 Core 的显卡驱动和简体中文字体。解压试玩包后运行 **SentinelFront.exe**。两套 PPO 策略已随资源提供，推理在 C++ 中离线完成。

1. 在机库按 **F9** 进入战术试炼。保留默认战区、驾驶员和种子 `7300000`，让程序自动驾驶。
2. 按 **3** 选择混合战术，敌方在 20.4 秒击毁中枢。按 **4** 重开同一局，启用自适应调节，驾驶员会守满 30 秒，中枢剩余 30 点耐久。
3. 按 **空格** 暂停，按 **B** 推进到下一次小队决策，按 **Tab** 查看路径。试炼独立于正式存档。

| 机库按键 | 体验内容 |
| --- | --- |
| Enter / F6 | 亲自驾驶或观看三关战役，移动、开火即可接管演示 |
| F5 | 对比训练初期、中期和最终策略，逐回合检查动作与奖励 |
| F7 | 与 AI 队友挑战首领，观察本机 UDP 回环下的延迟和输入积压 |
| F8 | 对比单线程与多线程决策、剔除和模型细节，最多 4,096 台机甲 |
| F9 | 对照传统逻辑、旁路观察、混合战术和自适应调节 |

## 战术 AI 的实测结果

战役以 60 Hz 模拟。每 24 帧，行为树检查战场条件，PPO 策略从合法动作中选择小队战术。建议概率低于 40% 时恢复原有分工。旁路模式只记录建议，用来检验引入推理后战局是否保持一致。

每种配置运行 3 个战区 × 3 档模拟驾驶员 × 128 个留出种子。以下胜率均从敌方视角计算。

| 敌方决策 | 胜局 / 总局数 | 胜率 | 平均对局时间 |
| --- | ---: | ---: | ---: |
| 传统角色逻辑 | 59 / 1,152 | 5.12% | 19.27 秒 |
| 旁路观察 | 59 / 1,152 | 5.12% | 19.27 秒 |
| 行为树与 PPO 混合 | 107 / 1,152 | 9.29% | 23.38 秒 |
| 混合战术加自适应 | 104 / 1,152 | 9.03% | 23.54 秒 |

混合模式比传统逻辑高 **4.17 个百分点**。107 场胜利中有 105 场来自见习驾驶员，面对王牌驾驶员仍为 0 胜。训练和评测共用地图与驾驶员算法，结果只覆盖脚本对局。

[逐局记录](docs/tactics/paired.csv) · [分组统计](docs/tactics/summary.csv) · [初始权重对照](docs/tactics/initial.csv) · [训练日志](docs/tactics/training.csv)

## 从源码运行

在 Windows 上安装 Visual Studio 2022 的「使用 C++ 的桌面开发」工作负载、Windows SDK、CMake 3.25+ 和 Ninja。构建依赖随仓库提供，克隆后可以离线编译。测试需要允许本机 UDP 通信。

```powershell
git clone https://github.com/dk1-re/SentinelEngine.git
cd SentinelEngine
.\build.cmd Release
.\bin\SentinelFront.exe
```

`build.cmd` 自动运行 CTest。没有可用的 OpenGL 上下文时，可先在 PowerShell 执行 `$env:SENTINEL_GPU_TESTS = 'OFF'` 跳过图形测试。运行图形程序仍需显卡驱动。

```powershell
# 打开场景及行为树编辑器
.\bin\SentinelEditor.exe

# 从命令行复现四种敌方配置的对照实验
.\bin\SentinelAI.exe --tactics-bench 128 7300000

# 分别构建 Debug 和 Release，运行测试并逐字节对比十组回放
.\verify.cmd
```

<details>
<summary>Linux 无窗口构建与测试</summary>

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DSENTINEL_BUILD_LAB=OFF -DSENTINEL_BUILD_GL=OFF -DBUILD_TESTING=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure -j 4
./build/bin/SentinelCLI --ticks 900 --profile
```

</details>

## 代码导览

| 模块 | 从这里读起 |
| --- | --- |
| 引擎基础 | [稀疏集 ECS](engine/include/sentinel/ecs/registry.hpp)、[任务调度](engine/include/sentinel/core/job_pool.hpp)、[资源与物理](engine/src) |
| 渲染与动画 | [OpenGL 渲染器](engine/src/gl/renderer.cpp)、[GLB 动画](engine/src/model.cpp)、[GPU 计时与压力测试](docs/phase9.md) |
| 游戏 AI | [守卫感知、A* 与协作](samples/relay/guards.cpp)、[群体导航](engine/src/ai/flow.cpp)、[战术决策](samples/front/tactics/director.cpp) |
| 强化学习 | [批量模拟接口](samples/front/tactics/bridge.cpp)、[战役 PPO](training/tactics.md)、[练兵场训练与回放](training/README.md) |
| 编辑器与脚本 | [行为树可视化](samples/editor/graph.cpp)、[场景编辑与撤销](samples/editor/document.cpp)、[Lua 热更新](docs/phase7.md) |
| 双人协作 | [UDP 会话与输入重放](samples/front/duo/session.cpp)、[独立服务器和双客户端验证](docs/phase10.md) |

中继站的中文 AI 队友默认支持离线指令。[本地语言模型插件](extensions/local)可选，Qwen 权重需自行下载。依赖版本、源码与许可见[第三方说明](third_party/README.md)。
