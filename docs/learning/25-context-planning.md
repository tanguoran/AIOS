# 25 · 一次提问如何变成一张能操作的图

2026-12-21，AIOS v0.0.6，Canvas Protocol 0.2 自适应会话。阅读顺序为[当前运行契约](../canvas-0.2-runtime.md)、[决策 0020](../decisions.md)、[完整设计](../canvas-planning.md)。下文区分运行代码、自动化夹具和实际 UTM。

## 1　先分清三种连接

| 边界 | 交接物 | 当前谁执行 |
| --- | --- | --- |
| AIOS 与模型 | 兼容 OpenAI 的 HTTPS Chat Completions，`messages`、`tools` 和流式 SSE | 来宾 [CloudAPIBackend](../../src/inference.cpp) 调用 DeepSeek，模型返回文本或结构化函数请求 |
| 模型提议与画布 | `canvas_discover`、`canvas_inspect`、`canvas_apply`，以及仅对当轮授权目标开放的 `canvas_dismiss` | 图形进程的事件线程解析、核权、试绘、提交与核验。模型看不到帧缓冲，不能调用任意系统命令 |
| 来宾服务之间 | 有界 Unix 域消息、内核对端凭据和能力名 | 独立的 Core 审核业务操作。例子是单独获准的 `system_status` 读取存储可用性。画布提交不会给业务操作授权 |

**换模型和接工具是两个不同的扩展点。** 当前只实现了云端推理，统一边界为 [IInferenceBackend](../../src/inference.hpp)。DeepSeek 的 [Tool Calls](https://api-docs.deepseek.com/guides/tool_calls/) 让模型提出调用，程序执行后可以将匹配的结果放进后续请求。一次提问可能有多次 HTTPS 请求。Mac 只负责启动、注入凭据和按需转发问题。

MCP 规定宿主怎样通过客户端与服务器协作。典型客户端用 `tools/list` 发现工具，用 `tools/call` 调用，服务器还可以提供资源和提示模板。消息基于 JSON-RPC，可使用 stdio 或 Streamable HTTP。见 [MCP 架构](https://modelcontextprotocol.io/docs/learn/architecture)与[传输规范](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)。[MCP Apps](https://modelcontextprotocol.io/extensions/apps/overview) 也支持交互界面，可由兼容宿主在隔离的 iframe 中运行 HTML 资源。

当前 AIOS 没有运行 MCP 客户端、服务器或握手流程。工具目录由本地代码生成。AIOS 的自有契约进一步定义 VU、图元、Prefab、绑定、任务归属、焦点、撤销和写帧证据。未来如果接入一个日历 MCP 服务，可由 Core 的适配器发现和调用，筛选结果后再交给模型或绑定到原生 View。第三方返回的内容没有权限绕开授权或控制画布。

## 2　一题多轮的实际调用链

1. [Session](../../src/protocol_main.cpp) 接收小球输入，或由 [Shell](../../src/shell.cpp) 经 [Questions](../../src/canvas_questions.hpp) 转交 `ask` 问题。正式自适应会话中的自然语言问答都经过模型。未连接时提示连接模型，`ai local` 已移除。图形进程 `aios-protocol` 已降权到 UID 1000，事件线程持有完整场景、命中表、焦点、任务与授权。
2. [Conversation::command](../../src/conversation.cpp) 建立一题。先按用户限制决定能否使用视觉工具，再由 [PresentationPlan::make](../../src/presentation_plan.hpp) 结合选中目标、歧义、任务状态和语言线索判断复用、原位更新、比较、分步或新增。自动选择有启发式成分。多目标指代不清时请求澄清。需要时允许一次视觉复核。
3. 每次 `launch` 都经过 [prepareRequest](../../src/conversation_context.cpp)。重查完整消息链，读取本机快照，替换唯一的 `[AIOS context]` 数据块。首问、工具续轮、复核、异常恢复和收尾都走该入口。联网探测和旧版兼容会话另行处理。单纯移动鼠标或切换开关不发请求。
4. 工作线程通过 libcurl 发起 `POST /chat/completions`。按流拼接参数，检查结束原因与完整性后才交回主线程。[dispatchCalls](../../src/conversation.cpp) 检查授权、修订和别名，调用 [execute](../../src/ai_tools.cpp)。本机回执与工具调用 ID 配对。发生断流时沿用[学习记录 24](24-stream-recovery.md)的防重放约束。
5. L6 在副本试排及试绘，成功后才提交场景。主循环 `Session::paint → Display::present → UI::recordFrame`。写帧失败时撤回临时命中表，取消拖动，等待 250 ms 后重试。下一次 `tick` 可核对结果。时钟推进和控件事件仍在本地运行。

用户输入 `remove memo` 时，来宾核对标题和已显示的实例。单数必须唯一匹配。`remove all clocks` 可以跨任务匹配多个时钟。[BoardDismissal](../../src/board_dismissal.hpp) 把本轮引用限定在未固定的匹配窗口。模型可在一次 `canvas_dismiss` 的 `targets` 数组中传回完整集合，或在同一响应中分成多条工具调用。验证通过后只提交一次，保留原对象，再核对场景、新帧和命中区。下一次模型 POST 根据 `board.dismissal` 回答。`verified` 表示已确认，`unconfirmed` 或没有新帧时不能宣称已移除。

单数描述和窗口标题可能使用不同的语言或抽象程度。输入 `remove the recipe` 时，[Conversation::beginQuestion](../../src/conversation_context.cpp) 会在没有精确命中时准备本轮候选。`prepareRequest` 根据输入栏收起后的画面复核候选，并检查送进模型的摘要是否完整。模型从公开标题推断哪个是菜谱。`BoardDismissal::resolve` 在 `choose_one` 模式只返回选中的一个窗口，候选列表本身不能直接用于关闭。

批量创建优先使用一个 `canvas_apply.ops` 数组。[combineOperations](../../src/ai_tools.cpp) 也能合并同一响应中的多个纯新建调用或多个不冲突的内容补丁，要求除 `ops` 外的参数一致。每个新根按顺序预留空间，整组共用节点和面积预算。所有新根通过试绘后才发布。每个调用 ID 收到同一笔提交的回执。任务记录每一个新根，后续不能只凭最后一个窗口仍在就宣称整组可复用。

输入栏可能盖住白板底部。提交时，[UI::recordFrame](../../src/protocol_ui.cpp) 会记录上一帧是否有输入栏或回答面板。它们收起后，[Conversation::launch](../../src/conversation.cpp) 会让出事件循环，等不含旧遮挡的画面真正写出才生成请求。点击或拖动原生窗口可更新选择，点白板空白处可取消选择。`remove this one` 依赖实际点选，不能用历史任务猜测。明确点名的独立文字卡片则按本地显示文字匹配，详见[上下文与权限](../context-engine.md#位置与分工)。

## 3　C1 里保存什么

[ContextEngine](../../src/context_engine.hpp) 负责 L4 的逻辑职责。首版驻留在图形会话进程内，限单用户、单工作区、单目的地。没有把跨 App 权限数据库、系统级持久记忆或本地模型写进本次交付。

| 数据 | 本机保存与失效 | 获准后可提供 |
| --- | --- | --- |
| 任务 | 最多 16 个内存任务，记录状态、修订、关键词、所属根及最近已显示目标。核对点名与点选，关闭视图解除关联 | 当题状态、修订和指代是否有歧义 |
| 活动与历史 | 每任务最多 32 条事件，事件、可复用问题和最多 3 对普通问答按 30 分钟淘汰。单题共享派生的回答不进入普通历史 | 摘要只取近期一条状态及申请、提交次数。原有问答历史另行检查，工具参数不作为跨题历史 |
| 画布 | 完整场景、排除区域、像素和真实 ID 归来宾 | 工作区、网格、场景与输入版本、写帧状态、相关视图的别名与范围、成对的空位选项。其他任务的正文不在摘要中 |
| 偏好 | 当前题优先，其次任务、项目、用户。允许 `visuals`、`density` 和 `motion`，全部在内存中 | 可关闭视觉、优先紧凑候选。减少动态效果目前只作为偏好传递 |
| 运行状态 | 当前接入网络状态，时效 2 秒。过期或缺失不得推断为正常 | `ready` 或 `unknown`，附来源和采样年龄。Core 存储状态仍需原有独立授权 |

普通自适应问答每次请求默认在 `[AIOS context]` 中发送 `board.windows`。来宾按最近成功写出的帧提供可见窗口的公开静态标题、类型、位置、大小和状态。Orbit 只有 A、B、WA、WB 在获得发现授权后提供外框，C、W 保持私有。清单不带网页、地址、窗口正文或输入框内容。摘要上限为 **1200 UTF-8 字节**，按整条记录裁剪。`board.complete=false` 表示清单不全。

按 K 或在串口执行 `ai context share once`、`ai context share session`，可为仅下一题或当前任务额外共享任务和相关布局。仅文字请求省略额外布局。选择「撤销共享」或执行 `ai context revoke` 会停发白板清单、停用画布工具、清除受影响的历史和关联并取消在途生成。已发送的内容无法撤回。改端点、换模型、遗忘和关云端会使旧会话失效。凭据不放进摘要、工具、日志或镜像。

## 4　C3 与 C2 如何一起决定摆在哪里

拿相机中间件类比，模型类似提交一次请求的上层。它可以描述内容与关系，运行时负责在当前资源和时序下判定请求能否落地。控制权和完整数据始终留在来宾。

- [planLayout](../../src/conversation_context.cpp) 从场景中排除固定、手动调整、焦点、拖动和其他受保护的根。用户明确选中再要求编辑才可跨任务编辑。摘要的 `v…` 只读引用、当题检查的数字别名与串口根 ID 分开，不能混用。
- [Planner](../../src/layout_planner.hpp) 在本次实验的 160 × 74 VU 画区按占用并集统计面积。后续[顶栏与浮球](29-canvas-overlay.md)将工作区扩为 160 × 94 VU。候选框左上角按 3 VU 网格枚举，与邻图保留 2 VU。返回最多三个成对的尺寸选项，包含方向、版本与是否需确认。同时核对单根上限、总面积、节点和图元余量。两块不相连的空地无法合并为一个可落位的窗口。
- 模型可以建议靠近、比较、分步或独立。布局先找原位可行解，再试移动一个可让位的同任务辅助根，横纵位移绝对值之和最多 12 VU。跨任务、距离更大或涉及两根时交给用户确认。最多两根，两根时每根不超过 12 VU。更复杂重排、自动折叠与半区以上专注模式尚未实现。
- [测量](../../src/assist_layout.hpp) 按字形、控件最小尺寸、内容边界与绑定求解。普通、紧凑、扩展三类候选先比是否需确认、移动数量和总位移。同等条件优先普通，再尝试给密集文字更多空间。紧凑偏好交换普通和紧凑顺序。每批最多两次离屏试绘。无旋转和动态绑定的静态标签可在 2.75 VU 内以 0.25 VU 步长避让，保留字号与邻近标记归属。精确布局跳过自动变形。
- [试绘](../../src/assist_proof.hpp) 借用真实字形图集，检查裁切、对比、覆盖、命中和必要的可见效果。方位示意还比较标题与正文以外的图形采样。非红色可见图形采样至少三个，正文或图中标签需能对应问题，标记采样点不能被文字压住。图形采样跨度至少达到 3 VU 和根短边四分之一中的较大者。此规则仅用于相应的自适应示意图，有可能拒绝极简但合理的构图。没有指定地图轮廓、卡片或固定坐标。
- `applyLayout` 在同一事务内提交内容与位移。等待确认时先冻结候选和依赖，G 展示前后轮廓及 VU 坐标。接受时复核场景、目录、输入和受保护状态。过期不强行覆盖。拒绝、新问题或选中别处会丢弃预览。撤销只保留最近一笔有效布局的逆操作，后续编辑冲突时整笔拒绝。业务对象不随视图删除。

## 5　C4 到底验证了什么

[ResultVerification](../../src/result_verification.hpp) 先绑定问题、场景代次、目标根、内容版本和所需证据。提交不等于写帧。显示和交互代次匹配才核对可见内容、目标标记与同帧命中。等待超过 500 ms 可先提示等待，最多约 2 秒，还受整题 120 秒期限约束。该过程不重发成功工具。

| 读到的状态 | 正确理解 |
| --- | --- |
| `last_http=200`，`last_outcome=done` | 通信和会话收尾成功。还需查看下面各项 |
| `last_commits=0`，`presentation=not_submitted` | 没有新内容落地，查看 `evidence`。旧帧与场景版本相等也不算本题成功 |
| `approval_required` | 用户还没接受重排。确认后查看 `layout_result`、`layout_rev` 和任务状态，不回写原模型提交次数，不恢复单题授权 |
| `shown` 或 `reused` | 新目标或原目标得到本地帧证据。原题复用须重查内容、场景和交互版本。复用保留原视图，仍需调用模型 |
| `partial`、`unconfirmed`、`invalidated` | 分别表示只确认部分要求、显示证据不足、目标被替换或隐藏。禁止通过重放补救 |

写帧是来宾设备层的证据，无法证明用户看到了屏幕或理解了结果。局部采样也不证明地图位置、业务数据和推理答案正确。当前绘制任务以本地可核实回执收尾，可能省略模型的最后一句解释。普通文本回答没有通用事实核查。未接入任意业务写入。用户是否真的能操作，仍要在 UTM 逐项核对。

## 6　操作和调试入口

使用已运行的 **AIOS Canvas 0.2**。在项目目录执行 `make connect02` 后检查 K 的目的地。正式验收只输入问题，跳过演示、预设和宿主的绘图入口。真实推理可能计费。下表中的短命令省略 Mac 端前缀 `python3 -B tools/utm-canvas02.py`。

| 操作 | Mac 端短命令或来宾第一串口 |
| --- | --- |
| 检查云端、上题、布局与共享 | `status`、`context`、`inspect`、`roots`。注意 status 的 `share=next` 属于一次性存储查询，新增摘要权限看 context |
| K 选择范围 | `share-once`、`share-task`、`revoke`、`context-default`。最后一项恢复默认白板清单和工具策略，额外共享关闭 |
| 选择目标 | 根据 `roots` 返回的本地编号执行 `select ID` 或 `unselect`。也可以在屏幕上指向现有视图 |
| G 确认 | `layout-preview`、`layout-accept`、`layout-decline`、`layout-undo`。用 Tab 选中后回车。仅按回车不代表授权 |
| 本机偏好与任务 | 来宾第一串口 `ai context pref next density compact`、`ai context pref project density forget`、`ai context pause`、`ai context resume`、`ai context done`。固定与解除固定用 `ai layout pin ID` 和 `ai layout unpin ID` |
| 结束 | `off` 后再次查 `status`，应为 `cloud=off key=missing`。更新前先经用户授权正常关机，可用 `poweroff`，待 UTM 标为 stopped 再执行 `make utm02` |

在 Linux 6.18.7 上，串口输入从 `drivers/tty/serial/amba-pl011.c` 的 `pl011_int` 到 `drivers/tty/n_tty.c` 的 `n_tty_read`。Shell 和图形进程通过 `net/unix/af_unix.c` 中的 `unix_seqpacket_sendmsg` 和 `unix_seqpacket_recvmsg` 转交问题和回复。工作线程走 `kernel/fork.c` 的 `kernel_clone`，HTTPS 数据到 `net/ipv4/tcp.c` 的 `tcp_sendmsg` 和 `tcp_recvmsg`，TLS 与 SSE 在用户态处理。触控与按键查 `drivers/input/evdev.c` 的 `evdev_read`。真实像素写入从 [Display 的 present 方法](../../src/display.cpp) 经 `pwrite` 到 `fs/read_write.c` 的 `ksys_pwrite64`。离屏试绘没有设备写入。断点或内存检查仅用假凭据测试机。

## 7　实际验证与失效样本

以下是当时镜像的实测记录。表中原题复用的 `last_requests=0` 属于旧版行为，当前重复提问仍会请求模型。

### 宿主与临时盘

- `make test-planning` 与 `make test-assist` 通过。场景试算复现[东京推演](../canvas-planning.md#东京案例推演)，32 × 26 VU 可不动旧根，40 × 24 VU 的布局夹具令时钟下移 12 VU。另测用户拒绝、旧预览失效、撤销冲突、只允许重测一次、确认后任务恢复与单题授权不复活。夹具只能证明几何和状态机。
- 在 8、8.5 和 16 px/VU 上测量真实字形，验证遮挡、合法避让、缺字反馈、采样集中、无关标签与正常分散图形。查看 `build/logs/plan-reuse-host.log`。最后一次完整回归里，宿主对合成大场景进行 500 次摘要构造，平均 112 微秒，观察到的最大摘要为 1184 字节，事件上限 32。该数值不含推理时延，也不能代表 ARM64 来宾性能。
- 沙箱内的宿主 Shell 测试曾因创建 Unix 套接字返回 `Operation not permitted`。用允许本地 IPC 的环境复跑，Shell 9 项、IPC 6 项均通过。自动化使用临时盘和本地模拟站。真实模型实验单列。

### UTM 和真实 DeepSeek

使用 `deepseek-flash`，单请求超时设为 90 秒，整题上限 120 秒。每题独立授权。没有用宿主发送绘制事务，没有启用兼容预设。模型生成有随机性，下面的差异也受当时画布和提问措辞影响。

| 轮次及问题 | 实测 |
| --- | --- |
| 第一版，等待东京会议并可自行决定是否显示秒数 | 4 次请求，1 次提交，时钟根为 (56,30) 48 × 39 VU。数字时间在走，未验证开关与指针联动 |
| 第一版，外拍前逐个核对电池、存储卡、镜头 | 3 次请求，1 次提交。左侧清单 (29,30) 20 × 22 VU |
| 第一版，比较采集 10、处理 8、等显示 16 ms 并自行揭晓合计和最慢项 | 6 次请求，先有无效申请，后续文字重叠，零提交。原画面未变 |
| 第一版，改问逐项对照三个耗时并自己揭晓 | 2 次请求，先收到 `approval_required`，零提交。G 中 Tab 选中、回车接受，时钟向右 9 VU 到 (65,30)，新增 61 × 29 VU 耗时图在 (2,54)，清单不动。场景和写帧同时到修订 3。关闭云端后电池可勾选，三项能依次揭晓 10、8、16 ms。该图揭晓前留白明显，没有独立验证最慢项标注与总数 |
| 第一版，同屏继续问「东京在日本的什么位置？我不太熟悉日本的地理。」 | 3 次请求，两次 `text_overlap`，零提交。未误报成功。此版接受布局后任务仍在 waiting，已改为由后续写帧回执独立结算 |
| 第二版，空画布问同一问题 | 4 次请求，两次 `missing_glyph`，零提交。只知道有不支持的字形，未保留原文或码点。补充常用符号与缺字时的修改建议 |
| 第三版，空画布问同一问题，再问与大阪相比更靠东还是靠西 | 首题两次 `text_contrast`，零提交。第二题一次提交，实际视图的标记和两个地名挤在左上角。C4 返回 `partial / schematic`。据此增加方位示意的提交前分布、文字和标记检查，并针对不同失败原因反馈 |
| 加入提交前分布检查，空画布重问原东京方位题 | 模型先检查和发现，首次申请 `invalid_request`，修正后 `proof_passed pass=0`。4 次 HTTPS、4 个工具、2 次申请、1 次提交，`shown / verified`。`commit_rev=frame_rev=1`，`matched=1`，末次摘要 928 字节。一个 72 × 30 VU 的 column 在 (44,33)，含标题、43 个标记的画区和说明。UTM 可见四岛轮廓、东京红点与地名，标注为示意、未按比例。没有接入地理数据源 |
| 原题再问 | 当时仍发起推理，模型两次申请 `invalid_or_stale_target`，6 次请求、5 个工具，整题到期。没有重复提交。随后把可复用的只读核验移到启动网络线程之前，并对实际返回的每批工具逐项核对本轮公布的清单 |
| 最终镜像，再问原东京方位题 | 3 次 HTTPS，`canvas_inspect`、`canvas_discover`、`canvas_apply` 各一次，紧凑候选 pass=1 通过。1 次提交，`shown / verified`。根为 (44,33) 72 × 29 VU，画区 16 个图元，末次摘要 929 字节。与上一镜像的 43 个图元不同，不能假设模型每次生成相同构图 |
| 最终镜像，原样重复东京方位题 | `presentation=reused evidence=verified matched=1 last_requests=0 last_tools=0 last_applies=0 last_commits=0`，场景修订与帧修订仍为 1，累计请求仍为 3。再次授权已消费，恢复 `share=default` |
| 最终镜像，保留东京图问「相机一帧预览中采集 10 ms、处理 8 ms、等显示 16 ms。我想逐项对照这三个耗时，自己揭晓哪一段最慢。内容简短一点。」 | 4 次 HTTPS，首次因 `text_overlap` 拒绝，修正后 pass=1，一次提交，`shown / verified`，修订 2。新视图 (2,33) 40 × 26 VU，旧图未动。两图顶端对齐，间距 2 VU。K 中实见接收方、累计 7 次请求、最近 935 字节和默认共享范围 |
| 最终镜像，关闭云端后操作 | `cloud=off key=missing turns=0`，任务与授权摘要已清。UTM 中按 Tab、回车，按钮旁出现「最慢段: 等显示 16 ms」。串口 `display_input` 从 0 到 1，`scene_rev=display_revision=2`，旧根位置不变。数据取自用户问题，未连接真实相机 |

### 回归结论和限制

最终版执行 `make -k test test-render test-protocol test-cloud test-canvas02` 返回 0。见 `build/logs/plan-reuse-regression.log`。其中 9 次模拟 HTTPS 检查逐轮投影、单次授权、仅文字、未列入工具目录的调用、无提交误报和中途撤权。另有 23 次模拟 HTTPS 检查恢复与防重放。此处的模拟用例与上方真实调用分开统计。

上版的地图更像轮廓，最终版以圆、折线和地名表示，地理准确性未经独立验证。最终相机视图的三项数值、按钮和结论可读，但数值旁的小图形仍挤在一起，比较信息主要靠文字。空间分布检查针对方位示意，目前没有覆盖任意图表内部的全部语义。不能将两个主题的成功推广为所有布局的稳定通过率。

最终两图直接放入空位，没有触发让位请求。接受重排在早期候选的 UTM 实测，修正后的任务结算、拒绝、失效和撤销使用宿主回归。新增的前后轮廓预览未在最终 UTM 复现。不同轮次的画布、构图和云端延迟有差异，未进行固定初始条件下的端到端延迟比较。下一步重点检查通用数值图的标记分布和实际可辨识度。
