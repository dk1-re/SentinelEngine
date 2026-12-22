# Sentinel Engine 操作与开发指南

**v0.12.0 · C++20 / OpenGL 3.3 / Lua 5.4 · 游戏 AI、强化学习、3D 战役与双人联机**

## 在实时战役里比较四种敌方 AI

从源码构建后运行 **`bin/SentinelFront.exe`**，试玩包直接运行 **`SentinelFront.exe`**。机库按 **F9** 进入战术试炼。程序自带训练好的战役与练兵场策略，离线运行不依赖 Python。

![实时战役里的敌方战术台](docs/tactics/command.png)

**复现一次防守逆转**。默认使用极光中枢、见习驾驶员和种子 `7300000`。按 **3**，敌方采用行为树与 PPO 混合决策，中枢会在 20.4 秒时被摧毁。按 **4** 用同一种子切到自适应模式，驾驶员会守满 30 秒，中枢剩 30 点。整个对照过程请让程序自动驾驶。

| 按键 | 操作 |
| --- | --- |
| 1 / 2 / 3 / 4 | 传统、旁路观察、混合战术、自适应。切换后用相同种子重开 |
| M / T / Y | 更换战区、模拟驾驶员、出生种子。T 也会恢复自动驾驶 |
| 空格 / N / B | 暂停或继续、暂停时推进一帧、暂停时推进到下一次小队决策 |
| F / Tab | 切换手动与自动驾驶、查看寻路轨迹 |
| R / Enter / Esc | 重试、结算后继续、返回机库 |

试炼与原战役共用战区、碰撞、弹道、动画和胜负规则。试炼不写入正式存档。普通闯关、F6 自动演示和联机模式均保留原逻辑。右侧颜色条表示最近 24 次实际下达的指令。旁路模式只记录网络建议，实际执行原有分工。

在 3 个战区、3 档驾驶员、128 个新种子的同条件评测中，传统敌方 AI 获胜 59 / 1,152 局，混合 AI 获胜 107 / 1,152 局。增益主要来自见习驾驶员，混合 AI 未击败王牌驾驶员。详细分析见[第十二阶段报告](docs/phase12.md)。

[训练与导入](training/tactics.md) · [对局明细](docs/tactics/paired.csv) · [按关卡与驾驶员汇总](docs/tactics/summary.csv) · [逐次决策](docs/tactics/orders.csv) · [逐项测试](docs/phase12-ctest.csv) · [实机验证](docs/Front-gpu12.txt)

```powershell
.\bin\SentinelFront.exe --tactics
.\bin\SentinelAI.exe --tactics-trace
.\bin\SentinelAI.exe --tactics-bench 128 7300000
.\bin\SentinelAI.exe --tactics-log 2 1 4 7300000
```

## 在 AI 练兵场检查策略如何改变战斗

从源码构建后打开 **`bin/SentinelFront.exe`**，轻量包直接打开 **`SentinelFront.exe`**。机库按 **F5**，观看青方机甲和紫方脚本争夺金色控制区。三个检查点都可以离线运行，无需安装 Python 或模型插件。

![训练完成的策略在第九回合反射主炮](docs/academy/arena.png)

1. **回看一次失败**。先看默认对局，青方在第 9 回合反射成功，第 14 回合却被对方的护盾反击。按空格暂停或重播，左右键逐回合查看，单击时间轴跳转。青色短线标记当前回合，橙色代表反射，红色代表伤害。
2. **比较训练阶段**。数字键 1、2、3 选择初始、中期、最终策略。右侧展示当前地图和对手下每份策略的 256 局换边实测胜率。M 切地图，T 换对手，R 换种子，F 切换速度。X 将当前整局写入 `userdata/replays`。
3. **检查出生位偏向**。用相同策略打双方，把占点目标设为 6 分，封闭西门的地图两侧胜率相差 69.14 个百分点。打开西门并镜像外侧掩体后，相差 4.69 个百分点。两张图使用同一组 256 个种子。其他目标分数的结果见[平衡评测](docs/academy/balance.csv)。

[第十一阶段实现](docs/phase11.md) · [从头训练](training/README.md) · [学习日志](docs/academy/learning.csv) · [换边评测](docs/academy/league.csv) · [示例回合](docs/academy/example.csv) · [检查点复现](docs/academy/reproduction.csv) · [逐项结果](docs/phase11-ctest.csv)

```powershell
$models = '.\assets\relay07\front\policies'
.\bin\SentinelFront.exe --arena
.\bin\SentinelFront.exe --replay "$models\example.duel"
.\bin\SentinelArena.exe --league $models
.\bin\SentinelArena.exe --balance "$models\final.policy"
.\bin\SentinelArena.exe --replay "$models\example.duel"
```

下方的联机模式和单人战役使用各自的实时 AI。练兵场专门研究双人同时决策，使用固定规则、离散战术和独立地图。

## 两名驾驶员，击破双星熔炉

从源码构建后打开 **`bin/SentinelFront.exe`**，轻量包直接打开 **`SentinelFront.exe`**。机库按 **F7** 即可与 AI 队友协作。按 **F6** 让两台机甲自动出击，按 **F9** 切换直连、轻度与重度弱网。按 **F3** 收起或展开网络监控。这个模式使用本机 UDP 回环，无需联网或模型权重。

![双星熔炉实机与客户端网络监控](docs/phase10-duo.png)

- **亲自驾驶**。WASD 移动，鼠标瞄准，左键连射，Shift 冲刺，Q 释放电磁脉冲。自动驾驶时执行上述操作即可接管。R 重开本机协作，Esc 返回机库。
- **配合队友**。护卫存活时首领免疫伤害。先清四名护卫，首领半血时再处理两名增援。两人相隔不超过 0.4 秒击中同一目标，后一次伤害提高 50%。靠近倒地队友并保持 1.5 秒可以救援。90 秒内击破守门者即获胜。
- **真正联机**。同一台电脑打开三个终端，在完整工程根目录各运行下面的一行命令。第三行带 `--auto` 供单人调试，两人手动驾驶时去掉该参数。两个客户端可以位于不同机器，可信局域网的地址配置见[联机手册](docs/phase10.md)。

```powershell
.\bin\SentinelServer.exe --host 127.0.0.1 43090
.\bin\SentinelFront.exe --join 127.0.0.1 43090
.\bin\SentinelFront.exe --join 127.0.0.1 43090 --auto
```

[实现与复测指南](docs/phase10.md) · [15 局弱网记录](docs/network.csv) · [独立服务器与双端日志](docs/phase10-loopback.txt) · [OpenGL 记录](docs/Front-gpu10.txt) · [逐项测试](docs/phase10-ctest.csv)

```powershell
.\bin\SentinelServer.exe --trace
.\scripts\verify-duo.ps1 -Profile 2 -Graphics
```

第一行在内存中用固定种子重放 15 局，第二行运行一个独立服务器和两个隐藏的图形客户端。联机程序一次承载一局，默认只监听本机。请将测试端口留在本机或可信局域网。

## 让 4,096 台机甲在同一张地图交战

从源码构建后打开 **`bin/SentinelFront.exe`**，在机库按 **F8**。轻量包的入口是 `SentinelFront.exe`。会战和所有性能测试都能离线运行。

![机甲会战实机与异步 GPU 计时](docs/phase9-range-shot.png)

1. **检查 AI**。默认场上有 512 台机甲。空格暂停，按 N 单步，看双方同一时刻开火和结算。按空格继续，T 切换单线程和四线程决策，观察青色 CPU 曲线。
2. **检查渲染**。先用滚轮放大，WASD 平移视野，按 C 切换剔除，看提交数量。按 L 切换分级模型，观察三角形与橙色 GPU 曲线。H 回到全景。高负载下建议保留分级模型。
3. **比较蒙皮**。按 1 选择 128 台，F4 切换 CPU 与 GPU 蒙皮。切换后图表重新采样。其他数量档位固定使用 GPU。按 5 运行 4,096 台，Esc 返回机库。
4. **带着分析工具玩游戏**。在机库按 F6 看三关战役。战斗中 F3 打开性能面板，F4 切换蒙皮。F2 查看材质和阴影，Tab 看 AI 的当前意图。

[技术设计和实测数据](docs/phase9.md) · [五轮 CPU 对照](docs/battle-runs.csv) · [显卡分阶段计时](docs/phase9-gpu.csv) · [压力记录](docs/battle-stress.csv) · [回放](docs/battle.txt) · [逐项测试](docs/phase9-ctest.csv)

```powershell
.\bin\SentinelFront.exe --range
.\bin\SentinelAI.exe --battle-bench 1024 120
.\bin\SentinelAI.exe --battle-trace
.\bin\SentinelAI.exe --battle-stress 4096 1800
.\bin\SentinelFront.exe --gpu-bench .\graphics.csv | Out-Null
```

最后一条命令按 1280 × 800 重放固定场景并写出 CSV。请选择新文件名。会战是独立的双阵营压力场景，采用邻域决策、即时命中和持续重生。下方战役保留 A*、掩体、弹丸飞行与任务规则。

## 驾驶机甲，玩一局《余烬防线》

从源码构建后打开 **`bin/SentinelFront.exe`**。演示包直接打开 **`SentinelFront.exe`**。需要 Windows x64、支持 OpenGL 3.3 Core 的驱动和简体中文字体。战役无需语言模型、网络或额外安装运行库。

![余烬防线机库实机，隼式四足机甲](docs/ember-hangar.png)

- **看完整演示**。按 F6，AI 自动挑战清场、守点和首领三关。按 Tab 看敌方战术、路径和 A* 规划次数。按 F2 依次检查法线、阴影和材质通道。移动、射击或使用技能可以接管练习，演示和接管均不写入进度。
- **亲自挑战**。按 Enter 出击。WASD 移动，鼠标瞄准，按住左键射击，Shift 冲刺，Q 或右键发出电磁脉冲。空格暂停，R 重试，Esc 返回机库。过关自动解锁下一关并记录最高分。
- **检查模型**。机库中按 Tab 看骨骼，按 1 至 5 预览待机、行走、开火、冲刺和倒地。工程附有生成这台原创机甲的脚本和可直接读取的 GLB 资源。

![断层熔炉实机，守门者的护盾、三向弹幕和追猎者的红色锁定线](docs/ember-boss.png)

[三关玩法、技术设计](docs/phase8.md) · [骨骼预览](docs/ember-rig.png) · [任务配置](assets/relay07/front/sectors.json) · [战役回放](docs/campaign.txt) · [OpenGL 测试](docs/Front-gpu8.txt) · [测试明细](docs/phase8-ctest.csv)

```powershell
.\bin\SentinelFront.exe --demo
.\bin\SentinelAI.exe --campaign
```

战役与下方的中继站游戏共用底层资源、渲染、碰撞和寻路。两个游戏各有独立入口与场景格式。`SentinelEditor.exe` 编辑中继站关卡，机甲战役通过 `sectors.json` 配置。

## 一分钟体验可编程玩法

打开 **`bin/SentinelEditor.exe`**，在编辑状态按 **F7**。免编译演示包直接打开 `SentinelEditor.exe`。脚本运行和 AI 派工均可离线体验。

![运行中的 Lua 玩法工作台，切换到第二版脚本后，青羽保留任务进度。下方显示最近 240 步 CPU 采样。](docs/lua-workbench.png)

1. **看脚本改变游戏**。默认脚本让青羽依次维修中继站，轮流在三个站点发出声音吸引守卫。用 WASD 移动，按空格暂停，N 单步。黄色标记指示上一次脉冲的位置。
2. **切换规则**。点击「逆向加速」。脚本切换到 v2，中继站脉冲顺序倒转，玩家加速，守卫减速。检查现场步数、得分和已维修的站点是否延续。
3. **试一次热更新**。点击「编辑」，把 `emit("pace", 1.6, 0.55)` 改为 `emit("pace", 1.9, 0.35)`，按 Ctrl+Enter 应用。改成越界的 9.0 再试一次，观察底部错误和正在运行的版本。点击「取消」可还原正在运行的代码。
4. **保存自己的玩法**。点击「写入关卡」，Esc 返回编辑器，Ctrl+S 保存为 JSON。F5 开始模拟，Ctrl+3 查看系统耗时。独立游戏支持通过 `--scene` 读取同一个文件。

[第七阶段设计、实测](docs/phase7.md) · [自带的脚本关卡](assets/relay07/pulse.json) · [双配置回放](docs/script.txt) · [10 万步内存对照](docs/script-memory.txt) · [测试明细](docs/phase7-ctest.csv)

```powershell
.\bin\SentinelEditor.exe --scripts
.\bin\SentinelRelay.exe --scene .\assets\relay07\pulse.json
.\bin\SentinelAI.exe --script
.\bin\SentinelAI.exe --script-stress
.\bin\SentinelAI.exe --script-profile .\trace.json
```

控制台最后一条命令把最近 240 步的系统时间线写入指定 JSON 文件。请选择新的文件名。第七阶段随工程附带 Lua 源码，直接静态编译，无需安装解释器。只打开可信来源的脚本关卡。

## 一分钟体验群体导航

从源码构建后打开 **`bin/SentinelEditor.exe`**，在编辑状态按 **F10**。免编译演示包的入口为 **`SentinelEditor.exe`**。本实验无需模型、密钥或联网。

![1024 架运输机在中继站往返。箭头显示所选站点的方向场，红色圆形区域会提高通行代价。](docs/flow.png)

1. 选择 **1024**，勾选 **方向场**，观察运输机怎样绕过设备去往 A、B、C、D 四座站。
2. 在交通密集处**点右键**，红圈内通行代价变为 9 倍。选择右侧的 B 站，再左键单击另一处空地。比较两次操作后「方向场构建」的增量。
3. 选择 **4096**，点击**运行三组对照**。程序在同一现场分别运行全量遍历、单线程网格和四线程网格，逐步比对位置、速度、目标与送达次数。看完结果按空格继续，按 Esc 返回原场景。

在 i7-13700 上，4096 个轻量智能体的 CPU 模拟单步中位数分别是 **21.111、2.820、0.815 ms**。128 个体时单线程网格最快。测试使用固定地图和种子，排除渲染及语言模型推理。界面使用点击时的实时场景，具体耗时随拥堵程度和机器而变化。

[第六阶段设计与复现](docs/phase6.md) · [三组对照实机](docs/crowd.png) · [五轮原始数据](docs/crowd-runs.csv) · [逐项测试](docs/phase6-ctest.csv) · [3600 步压力记录](docs/crowd-stress.txt)

## 中文 AI 队友与维修规划

青羽是一架维修无人机。它要修复 A、B、C 三座中继站，电池却只够修两站。按 F9 看它为什么修完第一站就返回基地。也可以赶在它之前修好一站，观察路线如何随之变化。

![第 396 步，青羽完成第一次维修和补能，正在飞往 B 站](docs/Editor-npc.png)

### 体验青羽

1. **看规划**。启动 `bin/SentinelEditor.exe`，在编辑状态按 **F9**。下方的金色行是当前动作，右侧显示实际搜索和导航数据。空格暂停，N 单步，Esc 退出模拟。这条快捷演示直接派发任务，可以在没有模型的机器上运行。
2. **试中文对话**。按 **F5** 运行场景，再按 **Ctrl+5** 打开青羽通讯。输入“请恢复全部中继站的供电”，按回车，点击“确认执行”。快捷按钮会立即改派，点“停止”可以中断作业。
3. **看长期记忆**。输入“记住 叫我北辰”，退出后再次打开通讯，问“还记得我叫什么吗”。点击“记忆”查看或清空本机记录。两份同时运行的程序不会自动合并各自的新记录。
4. **进游戏**。打开 `bin/SentinelRelay.exe`，**F9** 打开或关闭通讯。面板打开时角色停止接收移动指令，模拟仍在运行。三站供电后，还需要你走到东侧平台完成撤离。

[游戏实机画面](docs/Relay-npc.png) · [第五阶段设计与验收](docs/phase5.md) · [逐项测试](docs/phase5-ctest.csv) · [真实模型运行记录](docs/qwen-local.txt)

## 本地模型与离线指令

默认使用离线指令。仓库包含构建插件所需的源码与许可证，Qwen 权重请按下方的模型插件说明自行下载。

本机推理无需 API 密钥。只有面板显示 **Qwen 0.5B** 时才启用模型，消息旁标明“模型”“指令”或“系统”。记忆操作和快捷指令由确定性逻辑处理。模型支持闲聊和有限的任务意图，具体动作由游戏验证。模型可能误解自然语言，请核对建议再确认。面板中的“离线指令”支持“修复 B”“恢复全站”“返回充电”“停下”“报告战况”等说法。

## 编辑关卡与调试行为树

在 Windows x64 上构建或解压试玩包。需要支持 OpenGL 3.3 Core 的显卡驱动，以及微软雅黑、等线、黑体、宋体中的一种。从源码构建后运行 **`bin/SentinelEditor.exe`**。免编译演示包的入口位于解压出的主文件夹。请保留 `assets`。

1. **看一次决策**。按 **F8**。编辑器会真实执行 128 步并暂停，选中 3 号守卫。它的目击证据仍是 0，小队情报来自 1 号。下方高亮的分支说明了它为什么绕到侧翼。按 N 单步，空格继续，Esc 返回编辑。
2. **改一条巡逻路线**。选中 1 号守卫，拖动它身后的路线端点。也可以在右边拖动“视觉距离”数值。按 Ctrl+Z 撤销，Ctrl+Y 重做。
3. **改一个决策**。点击行为树末行的“航线巡逻”，把动作设成“原地扫描”。按 F5 观察守卫，Esc 停止。再按 Ctrl+Z 恢复原行为。
4. **换一张关卡**。Ctrl+2 切到资源浏览器，向下滚动并打开 [watchtower.json](assets/relay07/watchtower.json)。该场景增加了第 5 架守卫和目击证据阈值。按 Ctrl+Shift+S 可另存自己的版本。
5. **玩完整游戏**。启动 `bin/SentinelRelay.exe`，按 F6 观看原关卡的零抓捕通关，或按 WASD 接管。按 Q 诱敌、Shift 冲刺、E 激活中继器，最后前往东侧撤离平台。

[编辑画面](docs/studio-edit.png) · [性能面板](docs/studio-profile.png) · [第四阶段设计与验收](docs/phase4.md) · [逐项测试记录](docs/phase4-ctest.csv)

## 编辑器操作

| 操作 | 按键或手势 |
| --- | --- |
| 移动、旋转、缩放工具 | 编辑状态下 W、E、R |
| 选中、拖动、定位 | 单击视口或层级项，左键拖动，双击层级项聚焦 |
| 视口与行为树画布平移、缩放 | 中键拖动、滚轮 |
| 放置新对象 | 左侧“创建”后单击地面，或从资产面板拖入 |
| 对齐 0.5 米网格 | 勾选“吸附”或按住 Shift |
| 选择、移动、连接节点 | 单击节点看右侧属性，拖动卡片移动，从下方圆点连到下一级上方圆点 |
| 断开、删除 | 右键输入圆点，或选中后按 Del 删除节点或可删除对象 |
| 打开、保存、另存 | Ctrl+O、Ctrl+S、Ctrl+Shift+S |
| 运行或停止、暂停或恢复、单步 | F5、空格、N |
| 半速演练、直接查看第 128 步 | F4、F8 |
| 行为树、资源、性能、控制台、青羽通讯 | Ctrl+1 至 Ctrl+5 |
| 全站维修演示或运行中打开通讯 | F9 |
| Lua 玩法工作台 | 编辑状态下 F7，Ctrl+Enter 应用，Esc 返回 |
| 群体导航实验室 | 编辑状态下 F10，Esc 或 F10 返回 |
| 布局 | 拖动窗口标签停靠，使用“场景 → 重置窗口布局”恢复 |

编辑时修改的内容可写入 JSON。模拟时修改守卫感知和速度只影响当前实例。停止模拟后回到已有编辑状态。场景设备采用轴对齐碰撞体，按 90° 旋转，守卫朝向可连续调整。行为树画布支持“优先选择器 → 条件 → 动作”的守卫策略，点击条件后可调整分支优先级。

## 直接打开自己保存的场景

从完整工程根目录运行。精简包中去掉命令里的 `bin\`。

```powershell
.\bin\SentinelEditor.exe --open .\assets\relay07\watchtower.json
.\bin\SentinelRelay.exe --scene .\assets\relay07\watchtower.json
.\bin\SentinelEditor.exe --snapshot studio.png | Out-Null
.\bin\SentinelEditor.exe --crowd
.\bin\SentinelAI.exe --crowd
.\bin\SentinelAI.exe --crowd-bench 1024 120
.\bin\SentinelAI.exe --bench
```

固定回放按原关卡编排，改变障碍、感知或行为树后不保证仍然通关。游戏里的 F5 热重载仅更新受监控的资源。要读取修改后的外部 JSON，请重新打开该文件。

## 离线编译与测试

在 Windows 安装 Visual Studio 2022 的 C++ 桌面开发工具、Windows SDK、CMake 3.25+ 和 Ninja。[第三方源码与许可](third_party/README.md)都在工程内。测试需要允许本机 UDP 通信。运行下面的脚本前请关闭已启动的游戏、服务器和编辑器。

```powershell
.\build.cmd Release
.\bin\SentinelFront.exe
.\bin\SentinelEditor.exe
.\verify.cmd
```

`build.cmd Release` 会在测试通过后更新 `bin` 下的八个程序和两份训练动态库。`build.cmd Debug` 默认输出到 `build/win-Debug/bin`。`verify.cmd` 分别构建 Debug 和 Release，运行 CTest、实际 OpenGL 窗口测试，逐字节比较 900 步巡逻、801 步守卫演练、781 步青羽维修、960 步群体导航、900 步脚本演示、3,010 步机甲战役、480 步并行会战、15 局联机演练、20 局练兵场回放和 12 局实时战术对照的文本轨迹。可用 `SENTINEL_VERIFY_DIR` 指定新的绝对路径。Windows 无显卡 CI 可用 `$env:SENTINEL_GPU_TESTS = 'OFF'` 跳过三个 GPU 测试。

如只需要编辑器数据模型、AI、游戏逻辑和无窗口测试，可使用下面的配置。

```sh
cmake -S . -B build/headless -DCMAKE_BUILD_TYPE=Release -DSENTINEL_BUILD_GL=OFF -DSENTINEL_BUILD_LAB=OFF -DSENTINEL_GPU_TESTS=OFF -DBUILD_TESTING=ON
cmake --build build/headless --config Release --parallel 4
ctest --test-dir build/headless -C Release --output-on-failure --no-tests=error
```

### 可选的模型插件

主工程和插件的编译均可离线完成。重新编译插件时运行 `build-model.cmd`，会使用随附的 llama.cpp b5046 归档。权重可以从[固定版本的 Qwen 仓库](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF/resolve/9217f5db79a29953eb74d5343926648285ec7e67/qwen2.5-0.5b-instruct-q4_k_m.gguf)取得。假设将该文件放在工程根目录并命名为 `qwen.gguf`，可以使用下列命令。脚本只接受指定 SHA-256 的本地文件。

```powershell
.\build-model.cmd
.\scripts\install-model.ps1 -File .\qwen.gguf
.\bin\SentinelAI.exe --local
```

`--local` 会实际运行中文自我介绍、单站指令和全站派工，发生回退时检测失败。无模型可运行 `bin\SentinelAI.exe --partner` 单独验证规划与物理执行。

## 工程入口

| 目录或文件 | 职责 |
| --- | --- |
| [engine](engine) | ECS、固定时钟、调度、资源、物理、AI、UDP 传输与 OpenGL 渲染 |
| [director.cpp](samples/front/tactics/director.cpp) | 战术行为树、旁路观察、置信度回退与难度调节 |
| [sensors.cpp](samples/front/tactics/sensors.cpp) | 24 维小队观测、驾驶员反应、出生位置变体 |
| [bridge.h](samples/front/tactics/bridge.h) | 战役批量模拟的 C ABI |
| [tactics_ui.cpp](samples/front/tactics_ui.cpp) | 实时战术台、指令历史与暂停单步 |
| [tactics_tests.cpp](tests/tactics_tests.cpp) | 实时战术与并行训练回归测试 |
| [policy.hpp](engine/include/sentinel/ai/policy.hpp) | 带合法动作掩码的前馈策略推理 |
| [duel.cpp](samples/front/league/duel.cpp) | 同步动作、地图寻路、视线与奖励函数 |
| [bridge.h](samples/front/league/bridge.h) | 批量环境和推理的 C ABI |
| [training](training) | NumPy、Gymnasium、PyTorch PPO 和部署校验 |
| [match.cpp](samples/front/league/match.cpp) | 多策略对战、换边成绩与逐回合动作记录 |
| [league_ui.cpp](samples/front/league_ui.cpp) | 策略切换、动作分布、胜率及可拖动回放时间轴 |
| [league_tests.cpp](tests/league_tests.cpp) | 训练环境、动作遮罩、部署推理与回放测试 |
| [datagram.cpp](engine/src/datagram.cpp) | 非阻塞 IPv4 套接字与有界延迟队列 |
| [protocol.cpp](samples/front/duo/protocol.cpp) | 快照量化、输入批次和消息边界 |
| [session.cpp](samples/front/duo/session.cpp) | 槽位与时序校验、输入重放、插值和双向网络模拟 |
| [raid.cpp](samples/front/duo/raid.cpp) | 双人遭遇战、AI 选择目标、救援和命中回溯 |
| [coop_ui.cpp](samples/front/coop_ui.cpp) | 双人战斗界面和网络曲线 |
| [network_tests.cpp](tests/network_tests.cpp) | 真实回环、断线补位、过期快照、输入去重和回溯 |
| [verify-duo.ps1](scripts/verify-duo.ps1) | 自动启动三进程并比对最终状态 |
| [job_pool.hpp](engine/include/sentinel/core/job_pool.hpp) | 工作线程按需领取数据块、任务异常与同步边界 |
| [registry.hpp](engine/include/sentinel/ecs/registry.hpp) | 稀疏集 ECS 与并行多组件查询 |
| [slot_pool.hpp](engine/include/sentinel/core/slot_pool.hpp) | 固定容量对象池、代际校验和回收 |
| [field.cpp](samples/front/field.cpp) | 双阵营搜索、同步伤害、重生和三种解法对照 |
| [rig.cpp](samples/front/rig.cpp) | 机甲全精度网格和两级简化模型 |
| [skin.hpp](engine/src/gl/skin.hpp) | 显卡网格与骨骼调色板缓冲 |
| [metrics.hpp](engine/src/gl/metrics.hpp) | 异步读取 OpenGL 时间戳 |
| [bench.cpp](samples/front/bench.cpp) | 固定场景 CPU 和 GPU 对照、可见像素验证 |
| [measure-battle.ps1](scripts/measure-battle.ps1) | 重复测量、状态核验与 CSV 汇总 |
| [model.cpp](engine/src/model.cpp) | GLB 加载、逆绑定矩阵校验、四元数动画采样和线性混合蒙皮 |
| [build-walker.mjs](tools/build-walker.mjs) | 四足机甲建模、材质、关节层级和五段动画的离线生成 |
| [renderer.cpp](engine/src/gl/renderer.cpp) | 阴影、实例绘制、动态顶点与后处理 |
| [scene.frag](assets/relay07/scene.frag) | 金属度与粗糙度、GGX 直接光及动态点光 |
| [battle.cpp](samples/front/battle.cpp) | 战斗模拟、战术 AI、碰撞、粒子和三关回放 |
| [levels.cpp](samples/front/levels.cpp) | 任务校验、进度解锁和存档替换 |
| [presentation.cpp](samples/front/presentation.cpp) | 机库、战区与骨骼动画渲染 |
| [campaign_tests.cpp](tests/campaign_tests.cpp) | 模型、动作、战斗、任务和存档回归 |
| [program.cpp](engine/src/program.cpp) | Lua 虚拟机、内存分配器、指令限制和定长命令缓冲 |
| [director.cpp](samples/relay/director.cpp) | 输入绑定、命令校验、脚本发布与故障回滚 |
| [profile.hpp](engine/include/sentinel/runtime/profile.hpp) | 固定容量的系统耗时记录、中位数和 P95 |
| [script_lab.cpp](samples/editor/script_lab.cpp) | 实时代码编辑、文件监听、场景写入与性能轨迹 |
| [script_tests.cpp](tests/script_tests.cpp) | 脚本、回滚、内存、序列化和采样窗口测试 |
| [flow.cpp](engine/src/ai/flow.cpp) | 反向 Dijkstra、通行代价与共享方向场 |
| [crowd.cpp](engine/src/ai/crowd.cpp) | 空间分桶、并行邻域查询、局部避让与双缓冲 |
| [traffic.cpp](samples/relay/traffic.cpp) | 运输站、动态绕行区和三组逐步对照 |
| [traffic_lab.cpp](samples/editor/traffic_lab.cpp) | 交互实验、方向与密度叠加层、实时 CPU 统计 |
| [traffic_tests.cpp](tests/traffic_tests.cpp) | 方向场、并发一致性、碰撞和动态改道回归 |
| [measure-crowd.ps1](scripts/measure-crowd.ps1) | 按规模重复测量并导出 CSV |
| [planner.hpp](engine/include/sentinel/ai/planner.hpp) | 带状态去重和搜索预算的统一代价规划 |
| [partner.cpp](samples/relay/partner.cpp) | 作业点投影、GOAP、逐步运动及维修验证 |
| [inference.cpp](engine/src/ai/inference.cpp) | 异步推理、超时、取消、可选本机插件 |
| [npc](samples/npc) | 语法约束、意图校验、记忆检索、通讯面板 |
| [bridge.cpp](extensions/local/bridge.cpp) | llama.cpp C 接口、CPU 推理与约束采样 |
| [partner_tests.cpp](tests/partner_tests.cpp) | 规划、协作、记忆、推理和对话的回归测试 |
| [document.cpp](samples/editor/document.cpp) | 场景编辑、命令历史、行为节点与编辑和模拟状态切换 |
| [storage.cpp](samples/editor/storage.cpp) | JSON 编解码、格式校验、临时文件替换 |
| [viewport.cpp](samples/editor/viewport.cpp) | 帧缓冲、射线拾取、地面投影与变换 |
| [graph.cpp](samples/editor/graph.cpp) | 节点、端口、优先级与运行分支高亮 |
| [guards.cpp](samples/relay/guards.cpp) | 策略编译、感知、小队协作、A* 路径跟随和局部避让 |
| [editor_tests.cpp](tests/editor_tests.cpp) | 文件、命令、图结构、运行隔离及两张关卡的回归测试 |
| [CI](.github/workflows/build.yml) | Windows 双配置和 Linux 无窗口构建任务 |
