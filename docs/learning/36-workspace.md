# 36　全屏工作区、Orbit 预制件与视图关闭

2026-12-22　Windows 原生 QEMU，x86-64 和 ARM64。当前运行图见[代理与画布](../agent-architecture.md)。复现入口见 [Windows 手册](33-windows-cross.md)。

开发版新增了[按需整理白板](60-arrange.md)。点击「整理」或按 F8 可以让不同类型的窗口在同一网格上排列。用户手动拖放仍保持自由。

## 一块白板，三个坐标系

旧实现以 160 × 100 VU 固定画布居中。宽屏两侧或窄屏上下可以看到背景，却不能用作窗口空间。Orbit 的共享帧另外有 1280 × 800 像素限制。仅修改其中一项，模型、输入和显示仍然可能得出不同的可用范围。

1. 显示层通过 `FBIOGET_VSCREENINFO` 得到实际宽高。自 2026-12-29 起，`workspace::scale` 取 `max(1, min(W/159,H/99))` 的整数部分。`workspace::extent` 向下取完整的 3 VU 网格，`workspace::pixels` 居中。`UI::physical` 和输入命中共用这个原点，顶栏背景仍铺满宽度。见[当前规则与验证](59-grid-and-media.md)。
2. `Workbench` 在建立第一个目录时接收范围。顶栏占 `[0,6)`，空白位置不添加快捷操作。白板从 `y=6` 开始，允许窗口贴四边，内部仍按网格吸附。输入球以底边和水平中心定位，垂直方向离底边 5 VU。弹窗以实际桌面居中。回答预览优先寻找底部不会压住普通卡片的区域。整条底边都容不下 32 × 6 VU 预览时仍可能遮挡卡片。
3. `Conversation::boardState`、`canvas_discover`、工具参数、布局规划、试绘、拖动和最终提交使用当前目录的面积。布局规划器按实际占用计算剩余预算。单张辅助卡片的大小策略独立于 Orbit 窗框。已占满的白板不会被误报为空闲。
4. Orbit 的普通布局使用窗口内容区内的坐标。标题栏、边框和窗口操作始终由本地合成器持有。`--scene` 实验使用整个桌面的绝对坐标，外置控件单独投影。窗口移动不触发网页导航。最大化时输入球和系统确认层仍可使用。

| 来宾分辨率 | 逻辑桌面 | 顶栏下方的白板 |
| --- | --- | --- |
| 800 × 600 | 159 × 120 | 159 × 114 |
| 1366 × 768 | 195 × 108 | 195 × 102 |
| 1920 × 1080 | 192 × 108 | 192 × 102 |
| 2560 × 1440 | 180 × 102 | 180 × 96 |
| 3440 × 1440 | 243 × 102 | 243 × 96 |
| 3840 × 2160 | 180 × 102 | 180 × 96 |

QEMU 宿主窗口比例与来宾分辨率不同时，缩放显示可能另有黑边。黑边位于来宾帧缓冲之外。需要改变来宾比例时用 `AIOS-Display.cmd` 设置后重启。

## 三套 Orbit 预制件

在 A/WA 或 B/WB 中，模型可对 `canvas_layout` 提交完整声明。以下三种取值均有版本约束。原有 `@1.0.0` 保留用于兼容。

```json
{"version":"0.3","ref":"app/orbit/NavigationBar@2.0.0","variant":"daily"}
```

| 变体 | 适用场景 | 常规高度 | 控件 |
| --- | --- | --- | --- |
| `daily` 日常 | 经常切换网站 | 58 px | 后退、前进、刷新或停止、圆角地址框、蓝色确认键 |
| `compact` 紧凑 | 多窗口并排 | 46 px | 保留整套导航，缩短间距，青色确认键 |
| `reading` 阅读 | 给正文留空间 | 38 px | 后退、地址框、刷新或停止，Enter 访问 |

高度为基准内容区的实际像素，按窗口宽高等比调整。完整声明自动分配导航栏高度和余下的页面。把导航栏嵌进自定义场景时，模型决定它的位置和外框，页面另放。A 允许直接组合端口，B 只暴露已绑定组件和装饰。C/W 继续使用独立私有客户端。实现见 `orbit/controls.cpp` 的目录和 `src/native_binding.cpp` 的校验、展开及投影。绘制与输入复用 `native_paint.cpp` 和 `native_input.cpp`。

[日常版实测画面](evidence/36-daily.png) · [紧凑版](evidence/36-compact.png) · [阅读版](evidence/36-reading.png)

## 点击 × 之后

```mermaid
stateDiagram-v2
    [*] --> Window
    Window --> Hidden: 减号或 F2
    Hidden --> Window: 顶栏 Orbit 或 F1
    Window --> Closing: 点 × 或让 AI 关闭
    Hidden --> Closing: 让 AI 关闭
    Closing --> Launcher: 原会话结束，保留布局
    Launcher --> Launcher: 拖动或编辑网址
    Launcher --> Starting: 提交有效网址
    Starting --> Window: 新会话就绪，提交一次导航
```

普通卡片将 × 置于子控件之上，优先避开按钮。鼠标按下和抬起之间要求同一对象、同一已显示修订、同一命中区。若模态框出现、布局已换或鼠标移出则取消。`BoardControls::release` 在候选场景上解除固定并删除视图，成功后一次替换。`Conversation::userClosed` 撤销旧请求、选中状态和待批预览。已保存对象不随视图删除。用户的本地手势独立于模型的批量移除授权。

点 × 或让 AI 关闭 Orbit [直接结束会话](40-board-motion.md)，不再弹窗。已最小化的会话也可由 AI 关闭。原网页、浏览历史、表单和地址草稿全部丢弃。空地址框位于原窗口左上角，左边的六个点可拖动。只有本地校验通过且用户显式提交的地址才会打开新会话。小框不提供搜索，不把草稿发给模型，关闭后只保留可复用的 UI 布局。原窗口尚未绑定布局时使用日常版。

- A/B 系列的 `bridgeClose` 撤销一次性授权，终止旧 WebKit 并清理 `Session`、编辑器和旧帧。Core 授权动作序号在同一次启动期间递增，WebKit 的导航序号、文档和帧号随会话重置。新进程报到后，`userVisit` 重新执行地址和动作校验。
- C/W 的整窗客户端一并退出。新地址通过经过进程身份校验的本地 socket 传递一次。客户端按照离线或公网模式再检查地址，并等待新的服务状态。
- `orbit-launch` 使用 `waitpid` 回收子进程。旧进程树清零后才消费重开请求。请求文件只包含宿主进程身份，网址不写入启动参数或请求文件。`ai orbit status` 可查看 `window=collapsed`、窗口范围、当前布局与会话计数。
- App Surface 支持目前允许的最高 3840 × 2160 像素分辨率。共享帧按实际内容大小分配，配置代次使同一轮内改变尺寸再恢复原尺寸时也会重新确认帧。4K 对内存和模拟 CPU 的需求仍然更高。

[普通对象关闭入口](evidence/36-card.png) · [可拖动的空地址框](evidence/36-launcher.png) · [铺满白板的本地测试页](evidence/36-max.png)

## 复现与调试

在源码根目录的 PowerShell 运行。测试使用独立临时对象盘，默认 A/B 只访问来宾本地站点。给 `workspace_test.py` 传 `--mode WA`、`WB` 或 `W` 会主动访问 example.org，`--pictures` 只保存合成测试机截图。

```powershell
.\AIOS.cmd orbit-build all
$python = ".\.cache\win\python\python.exe"
& $python -B -X utf8 tools/cross/workspace_test.py x86_64 --mode A --resolution 3840x2160 --pictures
& $python -B -X utf8 tools/cross/workspace_test.py aarch64 --mode B --resolution 1366x768
& $python -B -X utf8 tools/cross/context_test.py all --orbit-ui-only
& $python -B -X utf8 tools/cross/context_test.py all --prefab-only
```

复现环境沿用 Windows 交叉编译工具链和锁定的 WPE WebKit 2.54.5。发布镜像的清单标识前缀为 x86-64 基础版 `f82729b77528`、Orbit `3fb52b5fe7ea`，ARM64 基础版 `09c89d489553`、Orbit `3ac8cd36a2eb`。四个 ZIP 的 SHA-256 和对应镜像清单分别核对。

对照 `build/logs/workspace-*/orbit-serial.log`。先看 `Protocol ready`，然后看 `ai canvas inspect` 的 `workspace`、`browser.bounds` 和 `display_revision`。关闭后应有 `remaining=0 rss_kib=0 fds=0`。重开时检查首条状态的 `action=0`、`back=0`、`document=0`。实际画面以首个可见帧和输入命中为准。仅有导航成功回执不能证明已经渲染。1366 像素宽时，QEMU 输出的 PPM 每行有额外填充，测试按文件实际行距解码。

Linux 6.18 相关入口包括 `drivers/input/evdev.c` 的 `evdev_read`、`drivers/video/fbdev/core/fb_chrdev.c` 的 `fb_write`、`net/unix/af_unix.c` 的 `unix_seqpacket_sendmsg`、`mm/memfd.c` 的 `memfd_create` 系统调用和 `kernel/exit.c` 的 `do_wait`。输入、呈现、共享帧和进程回收可以分别定位。用户态入口为 `src/display.cpp`、`src/protocol_main.cpp`、`orbit/surface.cpp`、`orbit/session.cpp` 和 `orbit/launch.cpp`。

## 下一步设计　时钟和日历共享时间服务

**后续进展**　[本机系统服务与实测](47-local-services.md)已经落地时钟、日历、忙碌区间、重复规则和到期队列。时区默认东京，可指定 IANA 时区。关机期间的到期记录静默保留。以下留存当时的提案与旧版行为。

提案时， `Session::updateClock` 读取系统时间后固定加九小时，`timeA.hms` 及指针绑定由画布刷新。工作日闹钟通过 Core 的 `clock.alarm.get/set` 保存，在 UI 运行时检查。尚无日历事件库、完整时区规则或独立后台调度。

```mermaid
flowchart LR
    OS["系统墙上时间与单调时钟"] --> Time["时间服务 · UTC、时区与订阅"]
    Time --> Clock["时钟状态 · 数字与指针"]
    Time --> Calendar["日历服务 · 查询与重复规则"]
    Time --> Scheduler["提醒调度 · 触发与去重"]
    Calendar --> Scheduler
    Core["Core · 对象、权限和修订"] <--> Calendar
    Core <--> Scheduler
    Model["模型 · 意图、规划和布局"] -->|"调用已授权能力"| Core
    Model -->|"选择预制件或组合图元"| Canvas["通用 Canvas"]
    Clock --> Canvas
    Calendar -->|"授权后的可见字段"| Canvas
    Scheduler -->|"系统通知"| Canvas
```

1. **先统一读时。** 在 L4 建立单一采样与订阅入口。以 UTC 时间点和 IANA 时区标识表达本地时间，单调时钟处理计时器和间隔。先提供读取、换算、按秒或分钟订阅，保留 JST 旧绑定作为兼容出口。相同精度合并唤醒，最后一个视图关闭即退订。用可注入的测试时钟验证跨午夜、闰日、系统校时和多个时钟同帧一致。走秒不产生推理请求。
2. **扩展原生服务目录。** 目前只挂接单个活跃布局提供方。按实例区分服务、端口、授权代次和订阅。每次重新绑定都核验权限。时钟和日历只声明状态、命令和可选数字钟、表盘、月历、议程预制件。模型可跨应用组合，Canvas 处理绘制和手势。验收时让 Orbit、两个时区的时钟和日历同时工作，关闭一个视图不影响其他订阅。
3. **再接日程对象。** 每条事件保留对象 ID、修订、原始时区、起止、全天日期、重复规则和提醒。全天按日历日期处理。查询限定时间区间，空闲状态、标题、正文和写入分别授权。模型判断自然语言意图，服务检查日期合法性、版本冲突和越权，返回可纠正的结构化错误。夏令时缺失或重复的本地时间需要明确消歧。写入冲突不可覆盖更新版本。
4. **最后独立调度。** 提醒随对象持久化，以事件、发生时间和提醒规则去重。进程重启、校时、时区规则更新后重算。关闭日历视图保留已保存日程与提醒。将取消提醒、删除日程与关闭视图区分开，先迁移现有工作日闹钟，再测试虚拟机重启后的漏发与重复触发。

提案时外部同步、数据来源和到期策略待定。当前仅操作来宾内的系统对象，未连接个人账户。
