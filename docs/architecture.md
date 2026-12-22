# 核心架构与扩展边界

## 从一次点击看完整调用链

```text
SentinelLab  ── 鼠标坐标 ──┐
                          ├─→  Sandbox.signal  ─→  EventBus.post
SentinelCLI  ── 脚本输入 ──┘                   │
                                              ▼
Scene.step  ─→  Dispatch  ─→  Movement  ─→  PatrolRoutes
                                              │
                          EventBus.dispatch  ←┘
                               │
                               ▼
                         CommandBuffer.flush
                               │
                               ▼
                      Registry  ─→  检查器 / 状态摘要
```

两个程序链接 `sentinel_patrol`，样例库依赖 `Sentinel::Core`。窗口、地图绘制和 Windows 消息处理只在 `samples/win32` 中出现。`Scene` 不知道守卫、地图、信标和窗体的存在。

信标是输入事件。处理事件时，`Dispatch` 先将改派操作放入命令队列。这样即使某名守卫在同一步刚好抵达巡逻点，`Arrived` 也能先更新下一路点，再由改派逻辑覆盖移动目标。`Patrol.SignalAndWaypointOnSameTickResolveAfterArrival` 固定了这个时序。

若同一步连续放置多个信标，按输入顺序提交。旧信标被销毁，最后只留下一个信标。距离相等时按守卫编号决定优先级，避免删除组件后遍历顺序变化导致决策变化。

## 实体与组件

`Entity` 带有槽位、代数和所属世界标识。销毁实体后槽位进入空闲链表，代数递增，耗尽代数的槽位永久停用。不同世界的第零号实体不会互相匹配。世界标识只在当前进程内有意义，状态摘要显式排除它。

每个组件类型有一份独立的 `Pool<T>`，维护以下三张表。

| 表 | 作用 |
| --- | --- |
| `sparse[entity.index]` | 定位稠密数组下标，缺失时使用无效哨兵 |
| `owners[dense]` | 反向校验实体身份，移除时修复映射 |
| `data[dense]` | 连续存放组件对象 |

移除组件时用最后一个元素补位，因此组件顺序和地址不会长期稳定。跨逻辑步保存实体句柄，需要使用数据时重新查询。组件要求移动构造、移动赋值和析构不抛异常，布尔标记可用空结构体表达。

| 操作 | 复杂度和限制 |
| --- | --- |
| 创建、验证实体 | 均摊 O(1)，槽位可复用 |
| 查询、删除单个组件 | 类型表平均 O(1)，池内 O(1) |
| 添加组件 | 均摊 O(1)，稀疏表首次接触较大槽位时需要扩容 |
| 销毁实体 | O(P)，P 为已注册组件类型数 |
| 多类型查询 | 从最小池出发，最多检查 k × m 次成员关系，m 为最小池大小，k 为类型数 |

稀疏表按最高槽位扩容。若某组件只属于少量高编号实体，分页稀疏表可能更省内存，需基于实际场景决定。

## 一个系统的最小示例

下列系统在遍历时修改组件值，把实体销毁推迟到本步末尾。把示例放入链接 `Sentinel::Core` 的 C++20 目标即可使用。

```cpp
#include "sentinel/runtime/scene.hpp"

struct Lifetime { int steps; };

struct Expire final : sentinel::System {
    void update(sentinel::World& world, sentinel::Tick) override {
        world.entities.each<Lifetime>([&](sentinel::Entity e, Lifetime& life) {
            if (--life.steps <= 0) world.commands.destroy(e);
        });
    }
};

int main() {
    sentinel::Scene scene;
    scene.add<Expire>("expire");
    auto& reg = scene.world().entities;
    const auto e = reg.create();
    reg.emplace<Lifetime>(e, 2);
    scene.start();
    scene.step();
    scene.step();
    return reg.alive(e) ? 1 : 0;
}
```

## 生命周期与调度

1. 在构建期注册系统，用 `scene.after("movement", "dispatch")` 声明依赖。系统名唯一，依赖允许前向引用。
2. 启动前用 Kahn 算法排序。同一时刻多个系统可运行时，优先选择注册序号较小者。缺失依赖、环和自环在任何系统启动前报错。
3. 按执行序启动。若系统启动失败，按逆序停止已成功启动的系统。失败系统内部已申请资源由自身的 RAII 成员管理。
4. 每个逻辑步执行系统更新、事件派发和命令提交。进入更新状态后禁止再次推进同一个场景。
5. 更新中的异常会停止场景，未提交工作被清空，已直接修改的组件值不会回滚。调试窗口通过构造新的 `Sandbox` 重置世界。
6. 正常退出和析构都按实际执行顺序的逆序停止系统。`stop` 不允许抛出异常。

`FixedClock` 累积纳秒与步频的乘积，避免直接取整 `1 秒 / 60` 产生长期漂移。每次外层推进默认最多追赶 8 步，超出部分单独计数，保留不足一步的余量。自动测试调用 `step` 时完全由输入步数决定时间。

## 队列、线程和内存

- `EventBus` 按投递顺序派发。订阅连接的所有权属于调用方，连接销毁或 `reset` 后，后续派发自动跳过该监听器。在回调中新增的监听器从下一个事件起生效。
- 事件与命令各自使用双缓冲。事件处理器提交的命令会在当前步末执行，事件处理器中新投递的事件留到下一批。命令中再投递的命令也留到下一批。禁止递归清空正在执行的队列。
- 注册表、事件、命令和场景只在模拟线程操作。`JobPool` 负责不相交的数据分段。`parallel_for` 即使某一段抛出异常，也会等待其余已提交作业全部结束，再把异常交还调用方。
- 同一线程池中的嵌套 `parallel_for` 回退到当前工作线程串行执行。普通 `submit` 结果由调用方管理，避免在饱和的池中等待提交给同一个池的新任务。
- `FrameArena` 提供有预算的 PMR 临时内存。空间不足时抛出 `std::bad_alloc`。释放前先销毁容器并等待所有借用内存的任务结束。基准中的平凡类型数组直接占用指定字节数，避免依赖标准库调试容器的额外分配。

## 接入下一阶段

渲染层可在步末读取只读世界，生成独立绘制数据。若引入 GPU 上传线程，绘制数据必须拥有独立生命周期。新的物理系统可使用依赖声明安排在移动之后，并将碰撞事件统一放进现有派发阶段。命令行样例继续保持无窗口、无 GPU 依赖。
