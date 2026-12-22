# AIOS 当前架构与故障定位

2026-12-22 · Windows 原生 QEMU · x86-64 / ARM64 · 自适应会话 · Orbit A / B / C 与公网配置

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
            Chat <--> Agent["AgentTurn · 决策校验"]
            Chat <--> RAG["AgentKnowledge · 临时检索"]
            Chat <--> Worker["IInferenceBackend · HTTPS 工作线程"]
            Chat <--> Canvas["Canvas · 试绘、事务、命中区"]
            Session <--> Canvas
            Chat <-->|"canvas_layout"| Provider["原生应用接口 · 当前窗口与公开目录"]
            Provider <--> Bridge["Orbit 适配器 · 端口、预制件与业务状态"]
            Chat <-->|"orbit_open"| Bridge
            Bridge --> Layout["Canvas 0.3 · 类型、来源、投影、绑定计划"]
            Layout --> Instance["Canvas 实例 · 草稿、焦点、命中、绘制"]
            Instance <-->|"动作与状态"| Browser["Orbit 浏览会话 · 导航与文档"]
            Instance <--> Surface["Canvas 窗框合成 · App Surface"]
            Surface --> Canvas
            Workspace["显示尺寸 → 全屏 VU 和系统顶栏"] --> Canvas
            Workspace --> Context
            Canvas -->|"悬停或选中"| Close["本地关闭 · 复验目标和显示修订"]
            Close -->|"仅移除视图"| Session
            Surface -->|"用户确认结束会话"| Quick["原位空地址框 · Canvas 输入组件"]
        end
        Private["C / W 独立客户端 · 私有预绑定和同一 Canvas 运行时"] -->|"App Surface 整窗"| Surface
        Private <-->|"私有会话"| Web
        Canvas --> FB["fbdev · 写帧结果"]
        FB --> Context
        Chat -->|"单独授权的状态查询"| Core["aios-core · 能力与对象服务"]
        Core <--> Data["vda · 用户对象盘"]
        Bridge -->|"发现、绑定、重排与单次导航"| Core
        Browser <-->|"Session · 尺寸、输入与帧"| Web["独立 web-runtime · WPE WebKit"]
        Quick -->|"用户提交有效网址"| Supervisor["orbit-launch · 等待旧进程回收后重启"]
        Supervisor --> Web
        Runtime["vdb · 只读浏览器环境"] --> Web
        Web --> Egress["受限出口代理"]
    end
    Q --> Input
    Port -->|"会话初始化"| Chat
    Worker <-->|"HTTPS · 决策、工具请求、答复"| Cloud["DeepSeek Flash"]
    Egress --> Sites["公共 HTTPS 网站"]
```

窗口、鼠标命中区和试绘副本由图形进程持有。Core 对持久对象和浏览授权负责。普通画布修改不逐条交给 Core。网页正文、网址、表单、原始像素和用户密钥不会进入白板清单。模型能读到公开标题、外框和授权结构，因此标题不适合承载秘密。

## 一题的执行顺序

```mermaid
flowchart TD
    U["用户提问或追问"] --> F["收起输入框 · 等待写帧 · 脱敏"]
    F --> P["生成当轮白板、候选引用、允许动作"]
    P --> D{"模型决定下一步"}
    D -->|"retrieve"| R["本机检索能力说明、窗口结构、获准回执"]
    R -->|"带来源和修订 · 最多两轮"| P
    D -->|"JSON 计划"| V{"OS 校验动作、目标集合与版本"}
    V -->|"可修正的格式错误 · 一次"| P
    V -->|"撤权、伪造或过期"| X["拒绝执行 · 保留画面"]
    V -->|"answer / inspect"| A["模型回答、澄清或只读检查"]
    V -->|"canvas"| C["模型参考当前容量并检查节点"]
    C -->|"可选草稿"| Draft["只读试排 · 字宽、换行和超出高度"]
    Draft -->|"尺寸反馈"| C
    V -->|"dismiss"| B["模型提交整组关闭引用"]
    V -->|"canvas_layout / orbit_open"| O["模型给出控件结构或受限站点计划"]
    C -->|"正式提交"| G{"OS 重新校验实际参数与当前状态"}
    B --> G
    O --> G
    G -->|"拒绝"| E["拒绝原因 · 不产生这次写入"]
    G -->|"合法"| W["试绘并提交 / 关闭 / 调用浏览器"]
    W --> T["复查新帧、实例、控件或浏览器回执"]
    T -->|"画布与浏览器界面"| M["最新投影和工具回执 · 模型收尾"]
    T -->|"独立导航请求"| N["Orbit 系统状态"]
    E -->|"画布参数可修复 · 最多三次自动改稿"| C
    E -->|"应用布局校验失败 · 未授权导航且未提交"| O
    E -->|"新建普通卡片仍未能提交"| Q["无工具云端正文 · 保留未提交状态"]
    E -->|"已无修改权限"| Display
    Q --> Display
    M -->|"格式损坏时只读补写一次"| M
    A --> Display["显示回答或明确的系统状态"]
    M --> Display
    N --> Display
    X --> Display
```

工具检查、试绘修正、模型答复均可能占用独立的一次 HTTPS 请求。每次发送前重新检查当前凭据目的地对应的授权、消息顺序和快照。模型输出的 JSON 决策不会显示在回答框内。查询和撤销不会重放已完成的写入。

### 谁决定什么

| 环节 | 模型决定 | OS 执行与校验 |
| --- | --- | --- |
| [当前环境](../src/conversation_context.cpp) | 解释标题、数量、语言及指代 | 以成功写帧的窗口为准。精确文本命中只标出序号，拖动锁定位置。候选引用逐轮失效 |
| [检索](../src/agent_knowledge.hpp) | 是否检索、检索词和证据如何使用 | 从获准的记录建立内存倒排索引，英语按词、中文按字和相邻双字匹配，较少出现的词权重较高 |
| [动作选择](../src/agent_turn.hpp) | 选择一个动作类别和所需窗口集合 | 签发当轮工具范围。目标须来自这一帧，重复、伪造、夹带或过期均不能提交 |
| [空间与试排](../src/ai_tools.cpp) | 根据 `board.fit` 选择呈现方式，按需给 `canvas_inspect` 提供 `draft` | [排版器](../src/layout_planner.hpp) 求出不挪动旧窗口的可用宽高组合。使用实际字体测量每段换行后的高度。试排没有写权限 |
| [编辑](../src/presentation_plan.hpp) | 选目标、布局、内容、图元和绑定 | 核对临时节点编号与根窗口所属关系。试绘通过才提交。实际渲染要求由计划字段决定 |
| [关闭](../src/board_dismissal.hpp) | 选一个或多个完整原生窗口 | 一次原子提交，核对场景、显示帧及命中区。只丢弃未保存视图，不删除已存对象 |
| [原生应用 UI](learning/35-native-canvas.md) | A 组合端口、预制件、图元与条件控件，B 安排预绑定组件和装饰，C 保留私有整窗 | Canvas 统一校验、命中、编辑和绘制。Core 核验授权和操作，重排不触发导航 |
| [网页](../orbit/bridge.cpp) | 请求访问用户明确指定的站点 | 字面地址替换为 targetA，具名站点锁定域名。首次绑定先校验布局再申请导航。重试不能更换目标或重放导航 |
| [结果](../src/result_verification.hpp) | 解释工具结果，写给用户的答复 | 区分尝试、成功提交和已写帧。中断或协议出错时显示系统状态，避免凭文字宣称成功 |

### 数据范围与时效

- 常规 A/WA 的已授权窗口摘要含内部可用尺寸 `viewport_vu` 和已编译的自定义 `scene`。模型可在决策、回答与重排时看到同一布局。重排覆盖整个内部场景，原生窗口边框、域名与安全提示由宿主管理。场景没有地址值、网页像素和历史。

- 白板清单独立占用最多 8192 字节，任务等其他上下文最多 1200 字节。清单不完整时，禁用需要完整窗口引用的操作。撤销共享后不再发送白板。
- 模型最多主动检索两次。每次在当前授权范围内重新排名，返回至多五条，合计不超过 2048 字节。窗口证据包含公开属性和渲染节点类型统计。最多四条同任务的历史回执仅在扩展共享时参与。没有向量库、网页抓取或跨会话持久记忆。
- 决策与首次执行可以使用检索结果。工具返回后应以更新的上下文及实际回执为准。回答格式错误的补写请求没有工具，无法重新提交。
- 在有白板授权的自动排版流程中，`board.fit` 随当前画面重新计算。系统保留输入球、回答预览和外部窗口所占空间。单列行数与汉字容量是估计值。草稿的 `draft_fit` 包含分项实测高度、总宽高和超出的高度。它只证明尺寸，工具实际提交时仍重新校验版本、控件和可见性。
- [交互循环](../src/conversation.cpp) 对可修正的 `canvas_apply` 失败返回 `feedback`，包含错误、当前尝试次数、剩余次数和零提交状态。模型收到最新投影和工具回执，重新选择参数。同一问题最多四次正式提交尝试，仍受原有 120 秒总时限约束。若模型直接放弃，系统最多再提醒一次。改稿期间保留原有目标集合，只可发现、检查和提交画布操作。已提交、撤权、版本变化或需要确认的操作不会触发自动改稿。
- 新建普通内容卡遇到空间、格式或文字排版问题且没有任何提交时，可向模型发起一次独立的无工具请求。仅发送原问题和当前允许的投影，解析结构化正文，回答栏单独标明画布没有更新。撤权、已有提交、目标过期、权限拒绝和待确认布局不走此路径。诊断保留 `presentation=not_submitted`，另以 `text_recovery` 记录正文结果。
- 官方 DeepSeek Flash 和 V4 Pro 请求显式使用[高强度思考](https://api-docs.deepseek.com/zh-cn/guides/thinking_mode/)。工具轮的推理字段只在本题内随工具消息回传，既不进入用户回答，也不进入跨题记忆。
- 当前 [IInferenceBackend](../src/inference.hpp) 实现为云端。将来本地模型须实现相同的 JSON 计划、工具请求、取消、上下文限制与错误协议，并通过相同的反例测试。模型运行位置变化不会自动增加工具权限。

## 仍需关注

| 故障点 | 可观察信号 | 后续设计方向 |
| --- | --- | --- |
| 误解指代，但所选引用合法 | 用户说的是甲，模型选了乙。版本及权限检查仍可能通过 | 为可逆关闭增加恢复入口。涉及持久数据的高影响操作单独确认 |
| 能力描述和实际执行契约分散 | 模型选错目标字段，或多个参数连续被拒 | 从一份版本化能力定义生成决策选项、工具参数和检索说明 |
| 用户在推理期间继续操作 | `stale_decision`、`interaction_changed` 或 `invalid_or_stale_target` | 无写入时允许模型读取变更摘要后重规划。已提交动作只回报结果 |
| 独立动作只能分题完成 | 一题中可以批量编辑或批量关闭，无法任意混合导航、编辑及关闭 | 设计有依赖关系的多步计划，每一步独立获得权限，完成后核对结果 |
| 关键词检索未命中或窗口过多 | `docs=0` 或 `board.complete=false` | 增加同一帧的分页检索，再评估本地语义索引。每份派生数据继承原授权及撤销版本 |

## 从一次故障开始查

串口执行 `ai status`。先看 `action`、`decisions`、`retrievals`、`docs` 和 `corrected`，确定模型走到哪一步。再看 `last_applies`、`last_commits`、`last_refusal` 和 `last_issue`。编辑后核对 `presentation=shown evidence=verified`，关闭后核对 `dismissal=verified` 和数量。只有工具调用数不能证明画布改变。

本机回归可运行 `tools/cross/context_test.py all`。它使用独立对象盘和模拟 HTTPS。实际模型的语义选择仍需单独采样。详见 [Windows 运行和调试](learning/33-windows-cross.md)。
