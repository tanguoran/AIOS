# 43　AI 创建和编辑独立 WebView 卡片

> 这份记录保留当时的实验行为。当前开发镜像已用[系统对象服务](45-system-objects.md)管理业务数据。绑定的清单与备忘录自动保存，倒计时跨关窗与重启继续运行。

这是 [v0.0.7 设计的 P1 首批实现](../web-cards.md#交付顺序与验收)。日常 Orbit 开发镜像从空白板启动，模型能根据任务设计卡片，在原来的 WebView 上修改内容，并把控件连到已开放的能力。[P0 的固定十卡](42-surface-cards.md)保留为独立压力测试。

## 先试一次

Windows 上正常关掉旧来宾，再双击根目录的 [AIOS.cmd](../../AIOS.cmd)。已配置 DeepSeek 且已构建 Orbit 时进入 WA。要指定 ARM64，可运行 `.\AIOS.cmd run aarch64 --orbit WA --deepseek`。双击 `AIOS-Orbit.cmd` 仅手动浏览，`run-cards` 使用离线样例。构建和模式选择见 [Windows 入口](33-windows-cross.md#在-windows-使用-orbit)。

1. 点底部输入球，或在空白启动页按 `/`。输入 `show me a recipe for huiguorou in Chinese with checkable steps and a separate 15 minute timer`。
2. 勾选前两步，拖动菜谱标题栏。再点输入球，输入 `make the remaining steps larger`。观察前两步的勾选、卡片位置和另一张卡的倒计时。
3. 如果需要保留进度，请点卡内的「保存进度」。如未生成按钮，可以要求 AI 添加。输入 `remove the recipe`，再问 `what is on whiteboard`。已保存的卡片关掉后，在白板获得键盘焦点时按 F3，可重开本次启动最近保存的一张。
4. 在 Orbit 按 Ctrl+L 或点击地址栏。启动时已有后退、前进、刷新或停止、地址输入与前往。页面尚未加载时，没有历史记录的按钮会置灰。只有提交地址或明确授权导航才会发起访问。

![独立临时机启动后的日常版 Orbit，地址栏和控件已经就绪](evidence/43-boot.png)

## 实际调用链与数据归属

```mermaid
flowchart TD
    Q["自然语言与当轮白板摘要"] --> L5["L5 Agent · 选择元素、样式和绑定"]
    L5 -->|tool_calls| MCP["进程内 MCP · system.canvas"]
    MCP -->|inspect / apply| CM["L6 CardsHost · 引用、版本、布局与整批校验"]
    CM -->|声明与视口| W["独立卡片运行时 · WidgetSDK + WPE"]
    W -->|每卡一份 Surface| UI["Living Canvas · 合成、输入与写帧"]
    UI -->|手势| W
    W -->|受检事件| CM
    CM -->|显式保存| C["L4 Core · 授权、去重、写入与回读"]
    C -->|保存结果| CM
    UI -->|实际显示结果| CM
    CM -->|role=tool · 成功或可修复原因| L5
    O["Orbit · 独立浏览会话"] -->|网页 Surface| UI
```

- **Agent**　每次提问从已发布的视图重建 `board.windows`。Web 卡片附带实例、文档修订、实际边界、选中状态、已勾选数、缩放能力和 `user_actions`。固定尺寸的控件仍能交互。`board.web_cards` 提供剩余槽位、最大连续空位、可用视口、网格和像素比例。拖动不会改变卡片身份。看板摘要区分倒计时的设定时长和当前剩余时间，当前值未投影给模型。
- **宿主**　`aios-protocol` 持有窗口、焦点、命中和显示。`v<轮次>_<槽位>_<代次>` 只在当轮有效。批量修改先全部试排，等待各候选文档的布局回执和对应修订的像素。旧帧、动画帧或收到请求都不能证明新内容已经显示。合成器写帧成功后才回传可核验结果。校验拒绝包含错误码和可用的修复信息，模型在原目标范围内调整，不能重放已提交操作。
- **卡片运行时**　每卡拥有独立 WebView、文档和本地状态。卡片共用一个运行时宿主，独立 WebView 不保证每卡独占一个进程。系统提供受控的 HTML、CSS 和 WidgetSDK，按 ID 更新原元素。勾选、输入草稿、滚动和计时留在实例内。卡片运行时 UID 1004 与 Orbit 网页 UID 1002 分开，卡片不能继承浏览器的公网出口或 Cookie。
- **业务**　时钟和倒计时由来宾时间驱动，点击、每秒走时和重排无需推理。`progress.save` 按钮的标签和保存目标由系统控制。宿主核对真实点击、通道、实例、文档代次和有效授权，Core 去重并校验写后回读。对象盘保留声明、视口和勾选 ID。关闭视图释放绑定，保留已保存对象。重开会创建新实例，私有输入、计时进度和 JS 堆不写入保存对象。

实现入口为 [工具定义](../../src/web_card_tools.hpp)、[Agent 派发](../../src/conversation.cpp)、[卡片契约](../../src/web_card.hpp)、[CardsHost](../../orbit/card_manager.cpp)、[WPE 运行时](../../orbit/cards-runtime.cpp)、[WidgetSDK](../../orbit/widget-sdk.hpp) 和 [Core](../../src/core.cpp)。

## 模型可以提交什么

| 操作 | 参数和约束 |
| --- | --- |
| `canvas_web_inspect` | 取当轮 `target` 对应的声明、文档修订、勾选 ID、尺寸与模式。排除输入草稿、网页、截图和磁盘对象键 |
| `canvas_web_apply` 的 `create` | 传 `title`、`viewportVU`、`elements`。可选 `style`、`at`、`resizable`。每卡独立尺寸，默认固定 |
| `patch` | 用当轮 `target` 和 `revision` 定位。按元素 ID 提交 `changes`、`append`、`remove`，或改标题、样式。未修改的输入和勾选继续使用原节点 |
| `layout` | 带目标与修订修改位置。可缩放卡允许调整实际视口、`window` 最大化和 `widget` 还原 |
| `close` | 带目标与修订关闭指定卡片。支持同批操作多个卡片。通用 `canvas_dismiss` 也支持只包含 Web 卡片的批次 |

一批 `ops` 最多涉及十张卡。Web 卡片变更与原生窗口写操作分开提交。视口按整数 VU 描述，最小 16 × 9，系统标题栏另占 3 VU。顶栏保留 6 VU，拖动按 3 VU 网格吸附。单份声明上限 12 KiB、64 个元素。元素 ID 在同卡内唯一。

| 类型 | 已接入范围 |
| --- | --- |
| 布局与内容 | `row`、`column`、`heading`、`text`、`badge`、`divider` |
| 交互与数值 | `check`、`input`、`clock`、`countdown`、`counter`、`meter`、`button` |
| 样式 | 文字色、背景、强调色、边框色、字号、字重、间距、内边距、圆角、对齐 |
| 按钮绑定 | `timer.toggle`、`timer.reset`、`counter.increment`、`counter.decrement`、`counter.reset`、`progress.save` |

模型可以自由组合上述声明。用户输入的文字按文本处理。这一版的 `elements` 不接收 HTML。[下一步的 HTML 卡片](44-html-cards.md)保留上述入口，并允许通过 `html` 和 `css` 创建另一种文档。两种文档都不能执行模型脚本或直接访问文件和网络。时钟与保存是首批绑定，尚未开放任意应用的业务调用。

## 真实模型与来宾像素

Windows 原生 QEMU、x86-64 WA、1600 × 900。各轮都使用临时对象盘、空白 Orbit 和授权的 DeepSeek 推理。模型收到自然语言和测试白板上下文，未收到卡片夹具、页面数据或脚本。截图由 QEMU 采集，未发给模型。每轮结束执行 `ai off`，核对 `cloud=off key=missing` 后关闭临时机。

**第一轮，中文输入。** 镜像 `441aacffb8d0`。从第一串口输入「把回锅肉做成一张可以勾选、能放大成窗口的中文步骤卡，旁边放一个15分钟倒计时。」模型选择了八步清单和独立计时器。

![首次创建的中文菜谱和独立运行的计时器](evidence/43-created.png)

勾选前两步，拖动菜谱后输入「把菜谱里还没勾选的步骤文字放大一些，保持已勾选的两步和倒计时不变。」前两项保留勾选，后六项字体变大。两张图中计时器从 14:58 走到 14:46。

![局部修改后保留两项勾选，另一张卡继续计时](evidence/43-edited.png)

**第二轮，键鼠输入。** 镜像 `9593dfcde893`。启动时用 `/` 进入提问，后续用鼠标打开输入球。输入和鼠标事件都经 QEMU 虚拟设备送入来宾。下表中的请求数包括工具结果回传模型后的收尾请求。

| 原句 | 模型请求 / 工具调用 / 提交 | 来宾证据 |
| --- | --- | --- |
| `show me a chinese huiguorou recipe with checkable cooking steps and a separate 15 minute timer` | 2 / 1 / 1 | 同批显示两卡，菜谱有 6 个可见勾选框。外框分别为 [119,6,59,63] 和 [119,69,59,28] VU |
| `make the remaining steps larger` | 3 / 2 / 1 | 勾选并拖到 [116,9] 后，实例代次仍为 1，文档修订 1 → 2，保留 2 项勾选 |
| `remove the recipe` | 2 / 1 / 1 | 菜谱消失，倒计时代次和修订不变，Orbit 导航计数仍为 0 |
| `what is on whiteboard` | 1 / 0 / 0 | 模型根据提交后的摘要回答 Orbit 和计时器，未再次改动白板 |

三个写入回合均出现 `web_display=verified`，均未触发修复。自然语言的具体输出会变化。两轮各自记录，不把中文画面和英文回答当作同一个会话。

![第二轮只关闭菜谱，模型正确指出余下的 Orbit 和倒计时](evidence/43-inventory.png)

**追加场景，最大化后编辑。** 键入 `show me a resizable recipe card that can be maximized for huiguorou in chinese with checkable steps and a separate 15 minute timer`。首次模型曾把独立计时器做成菜谱里的一个分区。补充工具说明，明确独立操作的项目分别创建，同卡内行列共享外框。没有在本地按问题关键词决定卡片结构。

在镜像 `42732a7b8444` 上重试同一句，得到两张独立卡片。勾选两步、拖动后，从标题栏最大化到 [0,6,178,94] VU。通过此时仍可用的输入球追问 `make the remaining steps larger`。模型返回中出现一次 `tool_markup`，系统自动恢复。该轮 `last_requests=4`、`last_tools=2`、`resumed=1`、`last_commits=1`、`web_display=verified`。实例代次仍为 1，文档修订变为 2。还原后外框回到 [116,9,59,67] VU。两项勾选保留，后面三步放大，计时器继续运行。自然语言能否一次正确分卡仍取决于模型。

[查看最大化时的来宾画面](evidence/43-maximized.png)

![还原后保留原位置、勾选与其余三步的字号变化，右下方倒计时未重启](evidence/43-restored.png)

## 离线复现与调试

**2026-12-26 复核。** Windows 原生 QEMU 的 Orbit 开发镜像标识前缀为 x86-64 `42732a7b8444`、ARM64 `071965c7cf3c`。两种架构的 WA 都通过动态卡片交互和正常关机后离线重开，重开时恢复两项勾选，没有新增业务写入。P0 独立实验的两种架构均通过十卡 40/40 次点击，单卡脚本阻塞 12 秒时其余九卡 36/36 次点击通过。这项测试不覆盖共享宿主进程崩溃。真实模型证据来自上面的 x86-64 临时机，ARM64 采用模拟模型。

在仓库根目录的 PowerShell 中执行。测试使用临时盘和受控站点，模拟模型用假凭据。

```powershell
.\AIOS.cmd orbit-build all
.\AIOS.cmd test-cards all
.\AIOS.cmd test-mcp all
.\AIOS.cmd orbit-test all
```

要单独验证跨重启保存，可执行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/web_cards_test.py all --reboot`。每种架构在同一块临时对象盘上启动两次。第二次用普通开发镜像，不注入测试证书或密钥。先核对白板为空，再按对象键打开，检查两项勾选和写入次数。F3 的最近记录只在本次启动有效，跨启动的图形化对象选择器待做。

| 入口 | 核对内容 |
| --- | --- |
| [声明、布局和 Core](../../tools/test-web-card.cpp) | 依赖、非法样式和动作、原子补丁、四种宽高比、重放拒绝、跨实例隔离、进度回读 |
| [十卡实验](../../tools/cross/cards_test.py) | 十张固定样例独立命中，单卡脚本阻塞时操作其他九张。测试夹具只进临时镜像 |
| [动态卡片](../../tools/cross/web_cards_test.py) | 模拟模型先提交越权动作和过大尺寸，检查两次反馈后整批显示。勾选两步、输入私有草稿、滚动、移动、放大剩余步骤。最大化后删除顶部标签、追加底部进度，核对新标签和原草稿的像素。还原时检查滚动位置。另测过期修订、撤权和重新启用。保存一次，关闭再按 F3，进度恢复且写入次数仍为一。最后创建十张计数卡、交换位置再批量关闭 |
| [Orbit](../../tools/cross/orbit_test.py) | 默认导航栏的实际像素、键鼠访问受控页面、刷新、关闭和开启新会话。导航不能由安装控件触发 |

`ai status` 给出本轮 `last_commits`、`feedback_rounds` 和 Web 卡片显示结果。串口 `ai canvas cards` 按显示顺序输出每张卡的槽位、实例代次、文档修订、含标题的外框、就绪标记、勾选数、滚动量、最大化标记、已保存标记、写授权和帧号。`ai canvas cards list` 和 `ai canvas cards open <本机对象键>` 用于调试已保存卡片。`ai canvas cards revoke` 和 `ai canvas cards enable` 在本机切换时间与保存端口，旧授权不能沿用。

## 下一步

当前 Orbit 通过 [bridgeSize](../../orbit/bridge.cpp) 首次装入原生 Canvas 0.3 的 `app/orbit/NavigationBar@2.0.0` 日常布局，A/WA 仍可自由改绑，B/WB 保留预绑定，C/W 保留自主窗口。控件 WebView 和网页并置的实现顺序、焦点交接、导航不重放和对照验收见 [Orbit 混合卡片验证](../orbit.md#混合卡片验证)。外部 Linux 窗口、30 卡容量与 Mac UTM 仍需单独验收。
