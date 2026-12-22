# 练兵场训练、导出和部署

本页介绍 F5 练兵场。F9 实时战役的敌方模型使用独立输入和权重，参见[战役战术训练指南](tactics.md)。

观看对战或评测已有策略只需 Windows x64 的游戏程序和 `assets`。训练依赖 Python，随包未附带 Python、PyTorch 和 NumPy。以下命令从工程根目录执行。若尚未编译，先运行 `.\build.cmd Release`。

## 快速开始

本次检查使用 Python 3.11.9、NumPy 2.4.6、PyTorch 2.16.0+cpu、Gymnasium 1.4.0。可使用已有的兼容环境，也可在新虚拟环境中安装[依赖](requirements.txt)。安装依赖可能需要访问软件源。

```powershell
python -m venv .venv
$py = '.\.venv\Scripts\python.exe'
& $py -m pip install -r .\training\requirements.txt
.\training\run.ps1 -Python $py -Output '.\out\ppo-01'
```

已有环境时把 `$py` 设为相应解释器的完整路径，直接执行最后一条命令。训练输出目录必须尚未创建，脚本会保留已有实验。只测试接口可增加 `-Updates 2`，检查点此时只用于流程验证。正式默认值为 180，随机种子为 20261222。失败时保留中间结果，重试请选择新目录。

启动游戏检查新策略，或脱离模型读取动作记录。

```powershell
.\bin\SentinelFront.exe --arena .\out\ppo-01\final.policy
.\bin\SentinelFront.exe --replay .\out\ppo-01\example.duel
```

第一条命令在三个内置检查点之外添加第 4 个策略，默认选择新策略。数字键 4 可以切回它。青方使用选中的策略，紫方使用脚本。真实回放仅有动作和状态摘要，界面因此显示行动记录。

## 分步运行

```powershell
& $py -B .\training\train.py --output .\out\run-02 --batch 256 --horizon 32 --updates 180 --seed 20261222
& $py -B .\training\verify.py --policies .\out\run-02
.\bin\SentinelArena.exe --league .\out\run-02 128
.\bin\SentinelArena.exe --balance .\out\run-02\final.policy 256
.\bin\SentinelArena.exe --record .\out\run-02\final.policy 0 4000002 duelist | Set-Content -Encoding ascii .\out\run-02\test.duel
.\bin\SentinelArena.exe --replay .\out\run-02\test.duel
```

在其他构建目录测试时，两份 Python 脚本均可加 `--library` 指向 `sentinel_arena.dll`。`--league` 需要同目录下的三份策略。`--balance` 以同一策略控制双方。`--record` 依次接受策略文件、地图编号 0 到 4、整数种子、脚本名。脚本名可选 `random`、`rush`、`keeper`、`duelist`。`--replay` 逐回合复算并输出 CSV，有任一摘要不符时返回非零状态。

| 生成文件 | 用途 |
| --- | --- |
| `initial.policy`、`middle.policy`、`final.policy` | 第 0 轮、中间轮和最后一轮的 Actor 参数 |
| `learning.csv`、`run.json` | PPO 更新指标、训练配置、环境步数、完成局数与耗时 |
| `verification.txt` | 原生与 PyTorch 概率偏差、动作一致性、Gymnasium 双方接口检查 |
| `league.csv`、`balance.csv` | 三份策略的换边对战和五张地图的自对战统计 |
| `example.duel`、`example.csv` | 一场对局的动作记录及复算明细 |

## 用 Gymnasium 接自己的训练器

先将 `training` 加入 Python 模块搜索路径，或在该目录运行交互式 Python。青方编号 0、紫方编号 1。返回值中的 `action_mask` 标出可选动作，终局全为假。单环境适配器把未按掩码选择的离散动作映射成抢点，并用 `info["executed"]` 返回实际动作。原生批量接口对非法动作直接拒绝整批操作。

```python
import numpy as np
from arena import gym_env

env = gym_env(opponent="keeper", side=0)
try:
    obs, info = env.reset(seed=7, options={"map": 2, "goal": 9})
    while True:
        valid = np.flatnonzero(info["action_mask"])
        obs, reward, terminated, truncated, info = env.step(int(valid[0]))
        if terminated or truncated:
            print(info["turn"], info["outcome"])
            break
finally:
    env.close()
```

训练器直接调用 [Batch](arena.py) 以减少跨语言调用。原生库返回 `[N,2,32]` 观测、`[N,2,6]` 合法动作和 `[N,2,4]` 脚本建议。脚本建议只用于驱动对手，不传入学习者网络。每次提交 `[N,2]` 整数动作，取回双方奖励和 `[N,6]` 终局统计。Batch 不自动重置，调用方必须重置结束行。单个句柄由一个线程顺序驱动。C ABI 见 [bridge.h](../samples/front/league/bridge.h)。

## 训练边界

Actor 的输入是机甲自身视角下的 32 个特征，动作是六种战术。寻路、遮挡和攻击结算由引擎负责。采集时从合法动作分布抽样，评测时选择概率最高的动作。每十轮更新一次冻结对手，进行中的对局也会在该边界换用新快照。每轮采样 8,192 个双边环境步，学习者仅使用自己一侧的数据。GAE 在每个终局截断，避免把下一局首帧的价值混入上一局。

部署文件只保留 Actor 网络，没有优化器状态、Critic 或训练恢复点。当前训练脚本从头启动。各次测量应保留独立目录，并记录软件版本和种子。详细数据见[技术报告](../docs/phase11.md)。
