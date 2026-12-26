# 39　白板对象怎样变成可操作的目标

2026-12-22。原版中应用会出现在 `board.windows`，但被写成 `protected: true`，没有引用。`canvas_dismiss` 的参数枚举也只有普通卡片。模型即使完全理解了“关闭 Orbit”，也无法对这个窗口发起关闭。仅改提示词无法增加执行能力。

默认 MCP 入口现在把窗口状态、操作目录和本题的执行结果分开。可查看[当前系统工具定义和输入 Schema](evidence/40-system-capabilities.json)及[旧版快照](evidence/39-system-capabilities.json)。文件由 [test-capabilities.cpp](../../tools/test-capabilities.cpp) 调用实际目录构造函数导出，使用合成的实例信息。`inspected_with_orbit_A` 展示同一帧的卡片引用、应用引用和可用动作。

## 对象和操作

| 白板对象 | 模型可用的操作 | 系统如何执行 |
| --- | --- | --- |
| AI 绘制的卡片、时钟、食谱 | 改文字、样式、图形和子节点，移动、缩放、关闭 | 检查选中的根窗口、节点从属、版本、布局和写帧结果 |
| 手动放置、固定或被遮挡的卡片 | 可明确选中并操作，包括移到空白处和关闭 | 保留固定状态。自动排版避开它们 |
| 本地视图和预制件 | 移动、缩放、关闭。普通本地视图还可更新公开的文字和样式 | 维持原有所有权和私有绑定。不会开放模板内部节点或替用户触发业务 |
| 应用窗口 | 移动、缩放、最大化、最小化、还原、请求关闭 | 根据合成器已呈现的状态动态提供动作。内部控件布局仍走 `canvas_layout` |
| Orbit 小地址框 | 移动、隐藏、还原 | 只调整容器，不访问地址或启动网页 |

系统顶栏、模型输入入口和确认框由系统持有。取消授权、过期引用、非法坐标、未显示的中间帧及越过授权根节点的操作依然会被拒绝。窗口操作不读取私有表单、网页正文或用户凭据。关闭视图不删除已保存对象。

## 一次关闭怎么走

假设当前帧的临时应用引用为 `w7_1`。工具 `canvas_window` 的参数如下。

```json
{"target":"w7_1","action":"close"}
```

1. [场景摘要](../../src/conversation_context.cpp)从已显示的外框读取 `state`、`bounds` 和 `actions`。外框可操作性与应用是否已绑定 UI 独立。大幅布局声明超出白板预算时，先省略可选的 `scene`，保留对象引用和操作。仍放不下时标记部分清单，避免整批误操作。
2. [系统工具目录](../../src/capability_registry.hpp)把当前动作作为枚举。应用引用可单独传给 `canvas_dismiss`，也可传给 `canvas_window`。卡片可一次关闭多张。需要结束会话的应用与卡片必须分开提交，混合请求整批拒绝并返回 `separate_window_action`。
3. [调用分派](../../src/conversation_mcp.cpp)核对窗口代次、权限、场景和输入。模型只可以发起请求。参数中夹带 `confirmed`、使用旧引用、越过顶栏或改变其他对象都会触发检查。
4. [窗口宿主](../../orbit/host.cpp)让标题栏 × 和合法的工具调用共用 `Host::manageWindow`。关闭 Orbit 直接结束当前会话，丢弃未提交的输入，留下可移动的空地址框。最小化保留网页和草稿。
5. [事件循环](../../src/conversation.cpp)等待新外框和命中区写入显示帧，再核验窗口状态和边界。工具结果只回传一次，收尾即使重写也无法重放操作。

移动或缩放需提供最终完整的 `bounds`，单位为 VU，例如 `{"target":"w7_1","action":"move","bounds":[0,6,117,72]}`。移动保持尺寸，缩放遵循 `min_size_vu`。早期 `--scene` 外置控件实验的页面矩形由布局声明管理，外框不会额外承诺移动和缩放。

卡片使用 `canvas_inspect` 的 `plan.targets` 和 `relation=update`，取得节点别名后经 `canvas_apply` 提交。根节点可用 `geometry_editable` 表示外框可调。`canvas_dismiss` 只用窗口引用。[事务](../../src/protocol.cpp)在候选树内对选中窗口执行修改，校验后恢复仍存在的固定标记。失败不改原树，其他对象也不会被赋予修改权限。

## 历史实测 · 保留关闭确认框的版本

以下截图和实测数据保留当时的确认步骤。现行操作和验收见[学习记录 40](40-board-motion.md)。

Windows 原生 QEMU，x86-64 WA，1920×1080，独立临时对象盘。模型使用 DeepSeek，输入自然语言和合成白板。来宾管理用串口，输入问题和点击确认使用虚拟键鼠。

| 操作 | 结果 |
| --- | --- |
| [空白 Orbit 和麻婆豆腐食谱](evidence/39-before.png)输入 `close orbit` | [出现系统确认框](evidence/39-prompt-confirm.png)，等待用户选择 |
| 选择取消 | [会话保留](evidence/39-cancelled.png)。两次模型请求、一次工具调用、零提交，模型报告已取消 |
| 再次输入 `close orbit` 并确认 | [会话结束](evidence/39-closed.png)。两次请求、一次工具调用、一次提交，留下空地址框和食谱 |
| 单独将食谱固定，输入 `remove the recipe` | [只关闭食谱](evidence/39-pinned-removed.png)。一次提交，`dismissal=verified`，Orbit 未改变 |

另在开发中间版用公开的 `example.org` 测试。取消后导航次数、当前文档及已显示文档均保持为 1。确认后原窗口坍缩，食谱的位置和内容结构未变。正式镜像重测使用空白 Orbit。所有实测均核对 `cloud=off key=missing` 后关机。ARM64 使用模拟 HTTPS，未在 Mac UTM 接入真实模型。

## 复现与诊断

Windows 环境已安装时，在项目根目录执行以下命令。自动化只使用临时对象盘和合成测试数据。

```powershell
.\AIOS.cmd build all
.\AIOS.cmd orbit-build all
.\AIOS.cmd test all
.\AIOS.cmd test-mcp all
```

快速定位可单独运行以下场景。

```powershell
.\.cache\win\python\python.exe -B -X utf8 tools/cross/mcp_test.py x86_64 --mode WA --case guard
.\.cache\win\python\python.exe -B -X utf8 tools/cross/mcp_test.py aarch64 --mode WB --case windows
```

`guard` 检查遮挡卡片移出、固定卡片改标题和整批移除。[windows](../../tools/cross/window_access.py) 检查实际外框和像素、直接关闭、浏览进程释放、小条移动和隐藏恢复。另覆盖非法参数、跨题重用引用、越界和混合操作。宿主使用 `test-agent`、`test-context`、`test-assist` 和 `test-capabilities` 检查身份、预算、三种缩放比例和参数目录。

`ai status` 输出 `window_op`、`window_result`、`window_state`、`last_applies` 与 `last_commits`。例如 `window_op=close window_result=committed window_state=collapsed` 表示结束会话并显示空地址框。再用 `ai orbit status` 检查是否意外导航。只保留状态码和计数。

窗口操作本身在图形进程内分派。Linux 6.18 可跟踪键鼠 `read` 的 `drivers/input/evdev.c` 中 `evdev_read`、本地套接字 `sendmsg` 的 `net/unix/af_unix.c` 中 `unix_seqpacket_sendmsg`、画面 `write` 的 `drivers/video/fbdev/core/fb_chrdev.c` 中 `fb_write`。工具提交、客户端退出与成功写帧各有自己的完成时刻。

## 历史实测 · 双架构验收结果

Windows 原生 Zig 构建的 Orbit 镜像版本为 x86-64 `88a5bba30055` 和 ARM64 `21417cafca27`。两种架构在各自的临时 QEMU 来宾中通过以下检查。

| 命令 | 覆盖范围 |
| --- | --- |
| `.\AIOS.cmd test all` | 两种架构的基础镜像回归 |
| `.\AIOS.cmd test-mcp x86_64` 和 `.\AIOS.cmd test-mcp aarch64` | WA 和 WB 的模拟云端、Canvas 与 Orbit 工具、窗口生命周期、待处理预览下的键鼠关闭 |
| `.\.cache\win\python\python.exe -B -X utf8 tools/cross/orbit_test.py all` | C 模式离线关闭、沙箱进程释放和新会话重开 |

真实 DeepSeek 验收在上文的 x86-64 WA 来宾进行。ARM64 使用模拟服务验证同一套工具和执行逻辑。
