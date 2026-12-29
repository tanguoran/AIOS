# AIOS 当前架构与故障定位

2026-12-26 · Windows 原生 QEMU · x86-64 / ARM64 · 自适应会话 · Orbit 与独立 WebView 卡片

这两张图按当前源码绘制。第一张看进程和数据归属，第二张看一条命令从提出到验证的过程。长期的 L0–L6 分层见[系统架构](architecture.md)。

## 运行边界

```mermaid
flowchart TB
    subgraph Host["Windows 宿主"]
        Start["AIOS.cmd · 启动配置"] --> Q["QEMU · x86-64 或 ARM64"]
        Key["宿主凭据 · DPAPI"] --> Port["临时 VirtIO 端口"]
    end
    subgraph VM["来宾 · Linux 内核与 VirtIO"]
        Shell["串口 Shell"] --> Session
        Input["输入球 · 键鼠"] --> Session
        subgraph GUI["aios-protocol · 同一进程"]
            Session["Session · UI 事件循环"] <--> Chat["Conversation · 单题调度"]
            Chat <--> Context["ContextEngine · 任务、权限、当前帧"]
            Chat <--> Agent["AgentTurn · 目标、引用和计划校验"]
            Chat <--> Registry["CapabilityRegistry · 模型工具与 MCP Host"]
            Registry <--> Runtime["system.runtime · 时间、状态、检索"]
            Registry <--> UI["system.canvas · 发现、试排、事务、窗口操作、应用布局"]
            Registry <--> App["app.orbit · 控件目录、状态、导航申请"]
            Registry <--> Launcher["system.launcher · 程序坞卡片与原生应用开关"]
            Registry <--> Terminal["app.terminal · 外观参数"]
            Registry <--> Settings["system.settings · 系统设置"]
            Launcher <-->|"dock_card"| Canvas
            Launcher <-->|"linux_app"| Host["LinuxHost · 应用目录、窗口与代次"]
            Terminal <-->|"terminal_style"| Host
            Host <-->|"窗口缓冲与输入区域"| Canvas
            Settings <--> Canvas
            Registry <--> Personal["system.personal · 查询、创建、追加、修改、打开与申请删除"]
            Registry <--> Local["system.local · 时区、日程、换算、资源采样"]
            Local <--> Client
            Desktop["F4 提醒与 F5 资料库"] <--> Client
            Personal <--> Client["PersonalClient · 本轮对象引用、修订与系统确认"]
            Client <-->|"可选 PersonalViews"| Cards
            Session <--> Client
            Runtime <--> RAG["AgentKnowledge · 临时检索"]
            Chat <--> Worker["IInferenceBackend · HTTPS 工作线程"]
            UI <--> Canvas["Canvas · 试绘、事务、命中区"]
            UI <-->|"canvas_web_inspect / canvas_web_apply"| Cards["CardsHost · 卡片、文档修订与整批试排"]
            Cards -->|"绑定状态与已显示的窗口"| Context
            Cards <-->|"每卡一份 Surface 与命中区域"| Canvas
            Session <--> Canvas
            UI <-->|"canvas_arrange"| Arrange["白板整理 · 外框、间距与单步撤销"]
            Session -->|"顶栏或快捷键"| Arrange
            Arrange <-->|"外框快照与写帧核对"| Canvas
            UI <-->|"canvas_layout"| Provider["原生应用接口 · 当前窗口与公开目录"]
            Provider <--> Bridge["Orbit 适配器 · 端口、预制件与业务状态"]
            App <--> Bridge
            Bridge --> Layout["Canvas 0.3 · 类型、来源、投影、绑定计划"]
            Layout --> Instance["Canvas 实例 · 草稿、焦点、命中、绘制"]
            Instance <-->|"动作与状态"| Browser["Orbit 浏览会话 · 导航与文档"]
            Instance <--> Surface["Canvas 窗框合成 · App Surface"]
            Surface --> Canvas
            Workspace["显示尺寸 → 全屏 VU 和系统顶栏"] --> Canvas
            Workspace --> Context
            Canvas -->|"悬停或选中"| Close["本地关闭 · 复验目标和显示修订"]
            Close -->|"仅移除视图"| Session
            Surface -->|"点 × 或 AI 关闭，直接结束会话"| Quick["原位空地址框 · Canvas 输入组件"]
        end
        Private["C / W 独立客户端 · 私有预绑定和同一 Canvas 运行时"] -->|"App Surface 整窗"| Surface
        Private <-->|"私有会话"| Web
        Canvas --> FB["fbdev · 写帧结果"]
        FB --> Context
        Runtime -->|"单独授权的状态查询"| Core["aios-core · 能力与对象服务"]
        Core <--> Data["vda · 用户对象盘和 personal.sqlite3"]
        Core --> Queue["时区、重复规则与后台调度"]
        Queue <--> Data
        Bridge -->|"发现、绑定、重排与单次导航"| Core
        Browser <-->|"Session · 尺寸、输入与帧"| Web["独立 web-runtime · WPE WebKit"]
        Quick -->|"用户提交有效网址"| Supervisor["orbit-launch · 等待旧进程回收后重启"]
        Supervisor --> Web
        Volume["vdb · 只读 WPE 依赖"] --> Web
        Volume --> Widgets["cards-runtime · 离线 WidgetSDK 与独立 UI WebView"]
        Supervisor --> Widgets
        Widgets <-->|"声明、时间、输入、像素与控件事件"| Cards
        Client <-->|"system.objects · 业务查询和操作"| Core
        Cards <-->|"system.objects · 试绘后提交视图、转交真实输入"| Core
        Cards --> Dialog["系统删除确认框 · 用户独立决定"]
        Dialog -->|"一次确认"| Core
        Web --> Egress["受限出口代理"]
    end
    Q --> Input
    Port -->|"会话初始化"| Chat
    Worker <-->|"HTTPS · 决策、工具请求、答复"| Cloud["DeepSeek Flash"]
    Egress --> Sites["公共 HTTPS 网站"]
```

窗口、鼠标命中区和试绘副本由图形进程持有。Core 对持久对象和浏览授权负责。普通画布修改不逐条交给 Core。网页正文、网址、表单、原始像素和用户密钥不会进入白板清单。模型能读到公开标题、外框和授权结构，因此标题不适合承载秘密。

日常 Orbit 开发镜像有两个独立的 WPE 服务。网页通过 `web-runtime` 浏览，卡片通过离线的 `cards-runtime` 加载。每张卡片在独立 WebView 内解析[受检的 HTML、CSS、SVG](html-cards.md)或原有元素声明。控件事件和计时在本地执行，业务写入单独经过 Core。常规 A/B、WA/WB 首帧由原生 Canvas 0.3 装配日常导航栏，首次访问无需等待模型。将控件 WebView 与网页合成到同一窗口是[下一步设计](orbit.md#混合卡片验证)。

## 一题的执行顺序

```mermaid
flowchart TD
    U["用户提问或追问"] --> F["收起输入框 · 等待写帧 · 脱敏"]
    F --> P["读取当前帧、任务与权限 · 生成临时引用"]
    P --> Catalog["MCP tools/list → 本轮模型 tools 与白板摘要"]
    Catalog --> D{"模型决定下一步"}
    D -->|"直接回答或澄清"| Display["用户界面"]
    D -->|"tool_calls"| V{"目录、参数、批次与实时权限"}
    V -->|"合法读取"| Read["查系统、检索、读 Orbit、检查 Canvas 或草稿试排"]
    Read -->|"带调用 ID 的工具回执"| P
    V -->|"写入申请"| Guard{"版本、目标集合、试绘和授权复核"}
    V -->|"未知工具或非法混合批次"| Reject["整批停止，保留原画面"]
    Guard -->|"可修正且尚未提交"| Repair["错误和剩余次数 · 只允许原范围修正"]
    Repair -->|"新观测与收窄的工具"| D
    Guard -->|"过期、撤销或越权"| Reject
    Guard -->|"合法"| Write["Canvas 卡片事务、应用窗口操作或控件布局"]
    Guard -->|"linux_app"| Launch["核对可用应用、窗口与对话框。启动、激活或请求正常关闭"]
    Launch -->|"核对聚焦、显示或原窗口撤下"| Verify
    Guard -->|"dock_card"| Dock["校验目录绑定、卡片位置、页签与槽位"]
    Dock -->|"检查已写帧和本页点击区域"| Verify
    Dock -->|"布局未提交"| Repair
    Guard -->|"system_object_apply"| Object["Core 验证字段与修订 · 提交后不重放"]
    Object -->|"仅新建且原来允许绑定"| Attach["可选 · 唯一新对象的只读绑定与单视图创建"]
    Attach -->|"需要视图"| Trial
    Attach -->|"不需要视图"| Report
    Object -->|"后台保存或更新已有记录"| Report
    Guard -->|"canvas_web_apply"| Trial["按实例和修订试排 · 等待每张卡的布局和新像素"]
    Trial -->|"整批就绪"| Verify
    Trial -->|"提交前失败"| Repair
    Write --> Verify["核对对应帧、实例、命中及回执"]
    Verify -->|"清空写工具"| Report["模型收尾 · 异常时仅补写文字"]
    Report --> Display
    Guard -->|"orbit_open"| Nav["受约束的站点计划 → Core 一次授权 → Orbit"]
    Nav -->|"单独的导航回执"| Display
    Reject --> Display
```

普通问题首轮即可使用[当前能力目录](learning/37-mcp.md)。同一题可以先查 Orbit 再试排、更新白板。`canvas_apply` 在检查画布后才出现，`canvas_dismiss` 枚举可关闭的卡片和应用。`canvas_window` 描述 Orbit 外框及小地址框当前可以做的操作。[程序坞卡片与原生窗口](learning/56-launcher.md)用独立的 `dock_card` 和 `linux_app` 工具。只有本轮白板完整、权限有效、安装目录和窗口引用仍匹配才会执行。`terminal_style` 只改变外观。每轮确认凭据目的地、快照与工具消息的顺序。已提交操作不能通过收尾续问再次执行。网页导航保留独立的 JSON 计划及授权流程。`aios.canvas_policy=staged` 仅供旧分类决策流程回归。

用户指定的[整板排列](learning/60-arrange.md)走 `canvas_arrange`。同一外框可以有不同用途的引用。没有 `arrange_ref` 仅表示这次整理会绕开它。用户直接指定移动、编辑和关闭仍按对应工具的引用执行。应用内部控件排布继续使用 `canvas_layout`。

### 谁决定什么

| 环节 | 模型决定 | OS 执行与校验 |
| --- | --- | --- |
| [整理白板](learning/60-arrange.md) | 用户要求时选择排列方式、主窗、方向、目标占比，决定是否只移动，或请求撤销 | 校验本次窗口引用、几何和授权。按 3 VU 间距整批试排。固定项不动，最小化项不展开，单独核对显示结果 |
| [独立 WebView 卡片](html-cards.md) | 决定单卡或多卡、视口、HTML、CSS、SVG 和允许的绑定。按源码或样式局部修改，兼容原有元素格式 | 核对当轮引用和文档修订。WidgetSDK 解析声明、保留本地状态。整批试绘后 L6 核验显示，绑定按字段 ID 重建 |
| [个人对象服务](system-objects.md) | 用户明确要求时通过 `system_object_apply` 创建或追加字段，修改、打开或申请删除已有对象前用 `system_objects_list` 或日程查询 取本轮引用 | 基础与 Orbit 版的 Core 持有 SQLite，WebView 仅接收绑定字段。手输正文与条目不进入摘要。关闭与重启保留数据，删除需本机系统界面确认 |
| [本机服务](local-services.md) | 用 `system_clock` 换算时区，`system_agenda` 查日程、占用或到期记录，`system_calculate` 求值与换算，`system_device` 获取来宾资源 | Core 持有规则和通知队列。忙碌时段无标题或引用。明确要求显示刚存的记录时，只保留绑定该对象的一张卡片创建权限 |
| [当前环境](../src/conversation_context.cpp) | 解释标题、数量、语言及指代 | 以成功写帧的窗口为准。精确文本命中只标出序号。手动、固定和遮挡状态用于描述位置及自动排版。用户明确指定时仍能操作。同一问题内连续可见且身份和内容版本未变的窗口沿用引用。跨题、撤回或替换后失效 |
| [检索](../src/agent_knowledge.hpp) | 是否检索、检索词和证据如何使用 | 从获准的记录建立内存倒排索引，英语按词、中文按字和相邻双字匹配，较少出现的词权重较高 |
| [能力选择](../src/conversation_mcp.cpp) | 按每轮观测选择工具、目标或回答 | [统一目录](../src/capability_registry.hpp)根据帧、检查状态和授权提供参数约束。目标须来自这一帧，重复、伪造、夹带或过期均不能提交 |
| [空间与试排](../src/ai_tools.cpp) | 根据 `board.fit` 选择呈现方式，按需给 `canvas_inspect` 提供 `draft` | [排版器](../src/layout_planner.hpp) 求出不挪动旧窗口的可用宽高组合。使用实际字体测量每段换行后的高度。试排没有写权限 |
| [编辑](../src/presentation_plan.hpp) | 选目标、布局、内容、图元和绑定 | 核对临时节点编号与根窗口所属关系。试绘通过才提交。实际渲染要求由计划字段决定 |
| [关闭卡片](../src/board_dismissal.hpp) | 选一个或多个完整卡片 | [核对整批窗口](learning/38-selective-close.md)后原子提交，复查场景、显示帧及命中区。保留已存对象。答复重写沿用核验结果 |
| [应用窗口](learning/39-window-actions.md) | 选应用及移动、缩放、最大化、最小化、还原、关闭操作 | 核对窗口代次、边界和可用动作。[关闭 Orbit](learning/40-board-motion.md) 直接结束会话并清除未提交输入，最小化保留会话。按实际显示帧回报结果 |
| [原生应用 UI](learning/35-native-canvas.md) | A 组合端口、预制件、图元与条件控件，B 安排预绑定组件和装饰，C 保留私有整窗 | Canvas 统一校验、命中、编辑和绘制。Core 核验授权和操作，重排不触发导航 |
| [网页](../orbit/bridge.cpp) | 请求访问用户明确指定的站点 | 字面地址替换为 targetA，具名站点锁定域名。首次绑定先校验布局再申请导航。重试不能更换目标或重放导航 |
| [结果](../src/result_verification.hpp) | 解释工具结果，写给用户的答复 | 区分尝试、成功提交和已写帧。中断或协议出错时显示系统状态，避免凭文字宣称成功 |

### 数据范围与时效

- 常规 A/WA 的已授权窗口摘要含内部可用尺寸 `viewport_vu` 和已编译的自定义 `scene`。模型可在决策、回答与重排时看到同一布局。重排覆盖整个内部场景，原生窗口边框、域名与安全提示由宿主管理。场景没有地址值、网页像素和历史。

- 白板清单独立占用最多 32 KiB，任务等其他上下文最多 4 KiB。清单不完整时，禁用需要完整窗口引用的操作。撤销共享后不再发送白板。
- 模型每题最多主动检索四次，查询最多 512 个 UTF-8 字节。每次在当前授权范围内重新排名，返回至多十条，合计不超过 8192 字节。窗口证据包含公开属性和渲染节点类型统计。最多八条同任务的历史回执仅在扩展共享时参与。没有向量库、网页抓取或跨会话持久记忆。
- 决策与首次执行可以使用检索结果。工具返回后应以更新的上下文及实际回执为准。回答格式错误的补写请求没有工具，无法重新提交。
- 在有白板授权的自动排版流程中，`board.fit` 随当前画面重新计算。系统保留输入球、回答预览和外部窗口所占空间。单列行数与汉字容量是估计值。草稿的 `draft_fit` 包含分项实测高度、总宽高和超出的高度。它只证明尺寸，工具实际提交时仍重新校验版本、控件和可见性。
- [交互循环](../src/conversation.cpp) 对可修正的 `canvas_apply` 失败返回 `feedback`，包含错误、当前尝试次数、剩余次数和零提交状态。模型收到最新投影和工具回执，重新选择参数。同一问题最多四次正式提交尝试，受 600 秒总时限约束。若模型直接放弃，系统最多再提醒一次。改稿期间保留原有目标集合，只可发现、检查和提交画布操作。已提交、撤权、版本变化或需要确认的操作不会触发自动改稿。
- 新建普通内容卡遇到空间、格式或文字排版问题且没有任何提交时，可向模型发起一次独立的无工具请求。仅发送原问题和当前允许的投影，解析结构化正文，回答栏单独标明画布没有更新。撤权、已有提交、目标过期、权限拒绝和待确认布局不走此路径。诊断保留 `presentation=not_submitted`，另以 `text_recovery` 记录正文结果。
- 官方 DeepSeek Flash 和 V4 Pro 请求显式使用[高强度思考](https://api-docs.deepseek.com/zh-cn/guides/thinking_mode/)。工具轮的推理字段只在本题内随工具消息回传，既不进入用户回答，也不进入跨题记忆。
- 当前 [IInferenceBackend](../src/inference.hpp) 实现为云端。将来本地模型须实现相同的函数调用、工具回执、受限站点计划、取消、上下文限制与错误协议，并通过相同的反例测试。模型运行位置变化不会自动增加工具权限。

## 仍需关注

| 故障点 | 可观察信号 | 后续设计方向 |
| --- | --- | --- |
| 误解指代，但所选引用合法 | 用户说的是甲，模型选了乙。版本及权限检查仍可能通过 | 为可逆关闭增加恢复入口。涉及持久数据的高影响操作单独确认 |
| 检索说明与工具定义仍需分别维护 | 模型引用了已失效的字段 | 将检索说明也从能力目录派生 |
| 用户在推理期间继续操作 | `stale_decision`、`interaction_changed` 或 `invalid_or_stale_target` | 无写入时允许模型读取变更摘要后重规划。已提交动作只回报结果 |
| 独立动作只能分题完成 | 一题中可以批量编辑或批量关闭，无法任意混合导航、编辑及关闭 | 设计有依赖关系的多步计划，每一步独立获得权限，完成后核对结果 |
| 关键词检索未命中或窗口过多 | `docs=0` 或 `board.complete=false` | 增加同一帧的分页检索，再评估本地语义索引。每份派生数据继承原授权及撤销版本 |

## 从一次故障开始查

串口执行 `ai status`。先看 `agent=mcp`、`catalogs`、`mcp_calls`、`action`、`retrievals` 和 `docs`，确定模型走到哪一步。再看 `last_applies`、`last_commits`、`last_refusal` 和 `last_issue`。编辑后核对 `presentation=shown evidence=verified`，关闭后核对 `dismissal=verified` 和数量。若遭拒，查 `dismiss_issue` 和 `dismiss_retry`。应用窗口另查 `window_op`、`window_result` 和 `window_state`。只有工具调用数不能证明画布改变。

本机默认入口回归用 `.\AIOS.cmd test-mcp all`。它使用独立对象盘和模拟 HTTPS。`tools/cross/context_test.py all` 单独检验旧分阶段流程。实际模型的语义选择仍需单独采样。详见 [Windows 运行和调试](learning/33-windows-cross.md)。
