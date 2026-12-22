# 训练实时战役的敌方小队

使用 `training/tactics.py` 可以在真实 60 Hz 物理与战斗逻辑上训练。图形端只读策略文件，重放演示或切换模式均不需要 Python。以下命令均从完整工程根目录执行。源码构建可运行 `.\build.cmd Release`。需要单机训练时使用[练兵场指南](README.md)中相同的 Python、NumPy 和 PyTorch 环境。

## 从头训练一次

```powershell
$py = '.\.venv\Scripts\python.exe'
& $py -B .\training\tactics.py --output .\out\squad-01
& $py -B .\training\assess.py --run .\out\squad-01 --output .\out\check-01
.\bin\SentinelFront.exe --tactics .\out\squad-01\squad.policy
```

把 `$py` 设成实际解释器路径。两条脚本命令分别创建新目录，避免覆盖旧实验。正式训练的默认配置是 64 个环境、6 个工作线程、24 次小队决策的采样窗口、120 轮 PPO 更新。用 `--updates 2 --batch 8 --workers 1` 可快速检查接口。控制台最后输出导出一致性检查，失败时训练器返回非零状态。

已有内置权重时可以只做评测。第二行展示如何指定独立构建的训练库，第三行说明如何指定命令行程序。

```powershell
& $py -B .\training\assess.py --output .\out\bundled
& $py -B .\training\tactics.py --library .\build\win-Release\bin\sentinel_tactics.dll --output .\out\squad-02
& $py -B .\training\assess.py --exe .\build\win-Release\bin\SentinelAI.exe --run .\out\squad-02 --output .\out\check-02
```

`assess.py` 使用 Python 标准库，分别加载训练前和训练后的权重，核验每个种子、场景和驾驶员的匹配关系，校验旁路模式的累计帧摘要。未给 `--run` 时使用随包的[初始策略](../docs/tactics/initial.policy)与[最终策略](../assets/relay07/front/policies/squad.policy)。可用 `--count 8 --first-seed 8100000` 追加一组新种子。

| 文件 | 含义 |
| --- | --- |
| `initial.policy`、`middle.policy`、`squad.policy` | 初始、中期与最终 Actor。输入维数和动作空间与 F5 策略不同 |
| `training.csv`、`run.json` | 每轮指标、实际物理帧数、训练环境和跨语言推理误差 |
| `paired.csv` | 四种部署模式下逐局的战果、时长、指令计数和累计摘要 |
| `initial.csv` | 同一个混合控制器使用初始权重的结果，原始模式列仍标为 hybrid |
| `summary.csv` | 分驾驶员和战区汇总的评测，initial 代表未训练模型 |
| `orders.csv` | 选择的第一个种子、第二战区、见习驾驶员的四种决策记录 |

## 使用原生工具复测

```powershell
.\bin\SentinelAI.exe --tactics-trace
.\bin\SentinelAI.exe --tactics-bench 128 7300000 .\out\squad-01\squad.policy
.\bin\SentinelAI.exe --tactics-log 2 1 4 7300000 .\out\squad-01\squad.policy
```

- `--tactics-trace` 针对 3 个战区各跑 4 种模式，供自动验收比较。
- `--tactics-bench` 的参数依次为种子数、首个种子、可选策略路径。每个种子有 3 个战区 × 3 种驾驶员 × 4 种模式。`result` 从驾驶员视角记录，`lost` 才是敌方胜利。45 秒上限单列为 `timeout`，原战役不受该评测上限约束。
- `--tactics-log` 的参数依次为战区 1 至 3、驾驶员 1 至 3、模式 1 至 4、种子、可选策略路径。记录的是每条命令下达前的情形，结算耐久请查 `paired.csv`。
- 命令行评测遇到缺失或不兼容权重时返回失败，避免把经典 AI 成绩误报为学习结果。游戏端则提示模型不可用并继续以传统 AI 运行。

## 接口约定

[批量接口](../samples/front/tactics/bridge.h) 接受指向连续数组的指针。`tac_read` 输出 `[N,24]` 的 float32 观测和 `[N,5]` 的 int32 掩码。`tac_step` 在推进任一环境前检查整批动作，一次最多执行 24 个物理帧。结束行需要通过 `tac_reset` 显式重置，保留行的战区填 −1。单个句柄由一个线程操作，内部引擎线程池分发独立关卡。返回码 1 代表输入被拒绝，2 代表运行时异常，需要丢弃句柄。训练器从头训练，每份权重只包含部署所需的 Actor。

观测和奖励公式、评测范围、回退条件见[技术说明](../docs/phase12.md)。
