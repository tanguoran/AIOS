# 56 · 用一张卡片管理应用和窗口

**2026-12-28 · Windows 原生 QEMU，x86-64 和 ARM64。** [程序坞操作](../dock.md) · [能力全集](../capabilities.md#程序坞和原生-linux-窗口) · [Linux 应用接入](../linux-apps.md)

## 先试三个动作

在 Windows 构建配套 Linux 运行环境后，已配置模型的 [AIOS.cmd](../../AIOS.cmd) 可以使用终端和当前文件卷已安装的应用。想同时试微信和 GTK 示例，请用 [AIOS-Linux-Online.cmd](../../AIOS-Linux-Online.cmd) 或 [ARM64 联网入口](../../AIOS-Linux-Online-ARM64.cmd)。各入口按自己的文件卷列出应用。没有运行环境时仍可手动操作系统卡片。

1. 单击输入球左侧的四格，应用卡片从白板上展开。拖动卡片顶部，把它放到顺手的位置。应用和窗口两个页签分别解决“能打开什么”和“刚才的窗口在哪里”。按 F7 只展开快捷栏，再按 Enter 进入应用卡片。
2. 试着说“把我的文件放左边，右边上下分别放设置、提醒”。点击真实入口即可使用。没有排进首页的应用仍能翻页找到。想恢复时说“恢复默认程序坞”。
3. 在装有 Linux 运行环境的来宾里，说“打开终端”。手动最小化后再说“打开终端”，窗口会恢复。说“关闭终端窗口”会请求正常关闭。终端的 Shell 会随 PTY 结束，未完成的交互式命令可能中断。

![默认程序坞与底部快捷栏](evidence/56-dock.png)

## AI 能画到哪一层

底部的系统按钮始终可用。展开的视图参加 Canvas 合成、层叠、拖动、动效和点击检测。系统提供网格和紧凑两套预制件，也接受逐项编排。模型决定应用顺序、每项的位置与大小、图标卡或横排样式、强调色、页签和卡片位置。名称、图标、运行状态和真正的操作目标由系统提供。

下图都来自实际来宾。模型调用由本机测试服务模拟，样例数据仅存在于临时盘。

| 两列紧凑预制件 | 单独绘制三个入口 |
| --- | --- |
| ![两列紧凑的应用卡片](evidence/56-compact.png) | ![我的文件、设置和提醒使用不同大小与样式](evidence/56-custom.png) |

下面是一份有效的 `dock_card` 参数。三个矩形使用卡片内容区的局部 VU。请求成功后不会自动打开任何程序。

```json
{
  "action": "show",
  "view": "apps",
  "accent": "mint",
  "slots": [
    {"key":"folders", "x":0, "y":0, "w":39, "h":36, "tone":"mint"},
    {"key":"preferences", "x":40, "y":0, "w":40, "h":17, "style":"row"},
    {"key":"inbox", "x":40, "y":18, "w":40, "h":18, "style":"row", "tone":"violet"}
  ]
}
```

- `show` 可以只提供 `preset`（`grid` 或 `compact`），也可以提供上面的 `slots`。只更新 `accent` 时原布局保留。切换到 `windows` 时使用实际窗口列表，不能改写窗口身份。只想看总览时可以提交 `{"action":"show","view":"windows","position":{"x":0,"y":6}}`。
- `position` 使用整张白板的绝对 VU。86 × 53 VU 的卡片在系统顶栏下，避开底部 10 VU 的快捷栏。贴边时边缘优先，内部按 3 VU 网格吸附。槽位在 80 × 36 VU 内，所有坐标为整数。图标卡最小 12 × 13，横排最小 19 × 7。
- `hide` 收起，`reset` 显示居中的默认网格。应用页、位置和配色只在本次开机有效。用户手动选择的固定项、顺序和自动收起偏好仍由 Core 保存在 `system.desktop` 的 `dock` 分区。重启不会自动运行程序。

### 切换窗口

在深色模式下点“窗口”，可以看到当前窗口、已最小化的应用和待输入的 Orbit。下图在 1024 × 768 的临时机中从应用页点击终端，再打开窗口总览。选择一项会激活原窗口，切换本身不会触发窗口内的点击。

![深色窗口总览与真实终端](evidence/56-dark.png)

## 一次请求怎样落到真实窗口

```mermaid
flowchart TD
    U["输入球"] --> A["模型根据本轮目录选择动作"]
    A --> R["system.launcher 复查当前白板、身份和参数"]
    R -->|dock_card| D["LauncherLayout 检查本页槽位"]
    R -->|linux_app| H["LinuxHost 启动、激活或正常关闭"]
    P["点击四格或应用图标"] --> D
    P --> H
    H <--> W["应用独立的 Wayland 环境"]
    W --> F["帧缓冲、窗口代次与撤下事件"]
    F --> C["窗口栈和 Canvas 合成"]
    D --> C
    C --> V["核对写帧、焦点、点击区域和窗口身份"]
    V --> T["工具回执与新白板摘要"]
    T --> A
```

1. [白板投影](../../src/conversation_context.cpp)在提问时读取已写帧。[system.launcher](../../src/desktop_tools.hpp)提供 `board.dock.keys` 和 `board.linux_apps`。当前窗口的 `window` 由合成器分配，关闭后旧引用失效。客户端自报标题、终端内容、输入、截图、安装路径和登录数据都不进入模型。
2. [本轮工具目录](../../src/conversation_mcp.cpp)只在白板已就绪、完整且获准时发布工具。缺少 Linux 运行环境时没有 `linux_app`。只授予一次存储状态查询时，不同时发布程序坞与应用控制。模型不能通过这些工具指定可执行路径、运行参数、按键、脚本或安装包。
3. 用户说“打开终端”时，调用 `linux_app`，参数为 `{"action":"open","app":"terminal"}`。先匹配已存在的窗口，已最小化就恢复，启动中不重复提交。只有真实内容帧和点击区域就绪，才确认已打开。已安装的程序从当次目录取 ID，不能把某个安装位置永久当作某个浏览器。
4. `{"action":"close","app":"terminal"}` 请求关闭唯一目标。有多个可选窗口时，必须再传本轮的 `window`。旧引用、应用不符或模态对话框会阻止执行。只向客户端发送一次关闭请求。需要合成器回报对应窗口的 `GUI_GONE`，且新帧中窗口和原点击区域均已撤下，才返回 `window_closed`。进程是否退出另看 `app_state`。有应用内确认框时由用户处理，超时保留未确认状态。
5. 布局字段越界、入口重复、矩形重叠等问题在更改白板前拒绝。模型可在原绘制权限内修复。终端换肤由 `terminal_style` 单独处理，不能捎带命令。隐藏程序坞、改外观、重新打开卡片均不会重放启动和关闭操作。

## 原生窗口的顶部

![GTK 示例保留分页和菜单，顶部居中放置系统把手](evidence/56-gtk.png)

[系统外框](../../src/linux_host.cpp)从高 5 VU 的通栏收成高 3 VU 的居中把手。拖动图标或短横线可以移动窗口。绿色、黄色和红色依次对应最大化、最小化和关闭，移入把手会[显示按钮符号](evidence/56-hover.png)。可调整大小的窗口把手宽 27 VU，固定尺寸的窗口省去最大化，宽 22 VU。两侧空白可点到下层。最大化时系统横条贴住顶栏下沿，右侧常显还原、最小化和关闭。

客户区、指针坐标、弹出菜单和缩放手柄使用同一条边界。按钮切换外观时，点击位置不变。程序坞中的操作和 `linux_app` 都通过当前窗口标识调用管理器，和按钮的位置无关。

[Wayland 合成器](../../linuxgui/bridge.c)支持服务端装饰协商。[只读运行环境](../../tools/cross/linux_disk.py)将公共窗口按钮交给系统，[启动器](../../linuxgui/launch.cpp)设置 GTK 和 Qt 的装饰偏好。应用自己的标签页和业务工具栏继续显示。完全自绘标题栏的软件仍可能保留按钮。统一裁掉顶部像素会同时破坏工具栏和点击坐标，因此这里保留了客户端提交的完整画面。

## 复现与定位

在项目根目录的 PowerShell 运行，使用原生 QEMU 和临时盘。更新运行环境前先正常关闭日常机。普通使用直接双击 `AIOS.cmd`（已配置模型的 WA）或 `AIOS-Linux-Online.cmd`。

```powershell
.\AIOS.cmd linux-build all
.\AIOS.cmd build all
.\AIOS.cmd test-capabilities
.\.cache\win\python\python.exe -B -X utf8 tools\cross\capability_probe.py all --standalone
.\AIOS.cmd test-dock all
.\AIOS.cmd test-apps all --launcher
.\AIOS.cmd linux-test all
.\AIOS.cmd test-input all --linux
.\AIOS.cmd test-drag all
.\AIOS.cmd test-mcp all
.\AIOS.cmd test-cards all
.\AIOS.cmd test-shared all
```

另用 `.\AIOS.cmd linux-test-online all` 复测独立联网入口、未登录的微信、Orbit 公开 HTTPS 与冷启动。测试使用模拟密钥，不向真实模型提问。

可选 `.\AIOS.cmd test-apps all --launcher --chrome` 使用[已在本机准备的官方安装包](55-open-apps-terminal.md)，不下载或分发浏览器。先核对两个架构各自的 SHA-256，随后在临时盘本机确认安装，从程序坞启动。只看首次启动条款页面能否显示、收起和重新打开，不同意条款、不登录。

关闭 Chrome 首次启动页时，实测先收到窗口撤下，再收到进程码 `28`，对应 [Chromium 对条款未接受的记录](https://raw.githubusercontent.com/chromium/chromium/main/tools/metrics/histograms/metadata/stability/enums.xml)。系统按通用的窗口生命周期处理。最后一个窗口应请求撤下后，非零应用退出码单独记为 `exited`，不会把该窗口标成启动失败。合成器断线或进程异常信号仍按故障处理。进程先退出时仍等末窗撤下，窗口先撤下时允许短暂显示后台状态。

| 检查点 | 怎么识别问题 |
| --- | --- |
| 目录与授权 | [来宾探针](../../tools/cross/capability_probe.py)核对双架构 25 份参数协议，检查越权参数、重叠修复、移动与复位、旧窗口编号、重复开关、真实终端和未登录微信 |
| 本机安装的软件 | [应用测试](../../tools/cross/apps_test.py)在独立文件卷安装 NetSurf 或 Chrome，通过真实输入球和模拟模型重排首页、翻页、点击、最小化、恢复、关闭及再次打开。Linux 客户端没有联网网卡 |
| 显示与输入 | [程序坞回归](../../tools/cross/dock_test.py)检查点击卡片外部时不误触下层、切换窗口、高分辨率下的悬停与透明区域、拖动、GTK 的菜单和字体选择器、断线重启与 Xwayland 示例 |
| 多窗口总览 | [十卡测试](../../tools/cross/cards_test.py)在最大化的 Orbit 下保留十个 WebView，翻到窗口总览的下一页并切回一张卡片，检查点击没有穿透到卡片内容 |
| 状态排查 | 串口分别看 `LINUX ready`、`LINUX process`、`LINUX presented`、`LINUX close`、`LINUX unmapped`、`LINUX exit`。只出现关闭请求不能证明成功。不要依赖程序名称、屏幕位置或进程号猜目标 |

## 本次验证结果

Windows QEMU 的两套 Orbit 镜像分别为 x86-64 `4e3d0f3af3f7` 和 ARM64 `3483c63645c5`（摘要前 12 位）。下列程序均实际运行在来宾中。使用本机模拟服务返回工具调用，验证了从输入球、工具分派到窗口或卡片呈现的完整过程。真实模型理解自然语言的效果需要另行验证。

| 场景 | 两种架构的结果 |
| --- | --- |
| 应用与权限 | 实际导出 25 项工具，和[参数全集](../capabilities.tools.json)逐字节一致。不挂 Linux 卷时实测 23 项，无 `linux_app` 和 `terminal_style`，仍能编排系统入口。重复打开终端没有增加进程，过期窗口编号和重复关闭均未发给应用 |
| 已安装浏览器 | 临时文件卷安装 NetSurf 和 Chrome。从自定义程序坞点击启动、手动最小化、模型唤回和关闭，再启动和关闭。两次关闭各自对应一次请求，Chrome 的测试停留在首次启动页 |
| 登录与联网入口 | 普通 WA 和 Linux 联网版各自完成模拟密钥接入及清除，自动提问数为零。联网版同步显示微信登录页、加载 Orbit 公开 HTTPS，冷启动复核专用目录 |
| 客户端有对话框 | GTK 打开字体选择器后，未指定窗口的关闭指令没有递交给客户端。手动收起选择器后，可以关闭唯一的主窗口 |
| 客户端断线 | 主动模拟 GTK 客户端掉线。画面和点击区域撤下，重新打开获得新编号，仍能正常关闭。原有微信窗口未被重启 |

窗口布局联调另用十张 WebView 和一个 Orbit 检查总览第二页。切回卡片没有误点卡片内部。两种架构的十卡交互均通过 40/40 次点击，一张卡片阻塞 12 秒期间，其余九张均通过 36/36 次点击。

未使用日常对象盘、真实推理密钥或微信账号。Windows 双架构的测试结果不覆盖 Mac UTM。
