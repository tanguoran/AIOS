# 37　模型怎样通过 MCP 管理白板和 Orbit

本页记录第一版 MCP。窗口操作见[学习记录 39](39-window-actions.md)。Orbit 开发镜像新增的 `canvas_web_inspect` 和 `canvas_web_apply` 见[学习记录 43](43-ai-web-cards.md#模型可以提交什么)。

从 UI 的所有权看，普通窗口和应用内部布局都由系统 Canvas 管理。Orbit 公开页面表面、控件绑定、状态与可选预制件。模型能在同一题里先查应用，再试排和提交白板内容。例如让模型查看 Orbit 当前布局，把布局名放进旁边的时钟。

- [系统与 Canvas 导出](evidence/37-system-capabilities.json) 有空白、检查后带两个窗口和 Orbit A、运行时授权、两种导航范围的独立快照。
- [Orbit 导出](evidence/37-orbit-capabilities.json) 有两项查询定义和 A、B 两种实际返回值。
- [系统架构和执行顺序](../agent-architecture.md) 画出了进程、授权和回执路径。

这些 JSON 取自运行时同一套构造函数，用合成输入生成。快照展示不同授权条件，不会一次全部交给模型。下列窗口引用只在例子里有效。

## 系统把哪些 UI 能力交给模型

| 提供方 | 名称 | 模型能做的事 | OS 负责的边界 |
| --- | --- | --- | --- |
| `system.canvas` | `canvas_discover` | 查询 VU 工作区、图元、控件、样式和限制 | 以当前分辨率和系统顶栏为准 |
| `system.canvas` | `canvas_inspect` | 查可编辑节点和修订，传入可选 `plan` 及 `draft` 试排 | 返回临时节点别名，实测真实字宽与换行，不产生写入 |
| `system.canvas` | `canvas_apply` | 创建原生窗口，更新已选择窗口中的文字、样式、图形与交互 | 检查后可用。核对三个版本、根归属、布局和试绘。原子提交后复核显示帧 |
| `system.canvas` | `canvas_dismiss` | 选择一个或多个可关闭的普通窗口 | 只接受最新窗口引用。关闭视图保留已存对象。现行 [Orbit 关闭操作](40-board-motion.md)单独提交并直接结束会话 |
| `system.canvas` | `canvas_layout` | 选用预制件或声明应用内部场景 | 仅有可用布局提供方时开放。外框、应用数据、导航和权限保持独立 |
| `system.runtime` | `system_time`、`system_status`、`aios_retrieve` | 读 JST、单次获准的存储状态、检索当前能力说明和获准记录 | 存储状态经 Core。检索按当前权限重新排名，每题至多四次，每次最多十条、合计 8 KiB |
| `app.orbit` | `orbit_status`、`orbit_controls` | 查布局、视口、控件是否显示和可用绑定 | 只读。A/WA 公开端口，B/WB 提供预绑定组件 |
| `app.orbit` | `orbit_open` | 为用户请求的地址或具名主页申请导航 | 限定本轮目标，进入独立的 JSON 计划，Core 另行授权。查询与控件布局不能触发它 |

### 例一　批量关闭

`tools/list` 在有两扇可操作窗口时返回以下条目。没有可操作的普通窗口时，整项从目录消失。

```json
{
  "name": "canvas_dismiss",
  "description": "Close exactly the requested visible native windows, including dragged ones, in a single batch. Use refs from the latest board.windows. Never deletes stored objects.",
  "inputSchema": {
    "type": "object",
    "properties": {
      "targets": {
        "type": "array",
        "items": {"type": "string", "enum": ["d1_1_1", "d1_1_2"]},
        "minItems": 1,
        "maxItems": 2,
        "uniqueItems": true
      }
    },
    "required": ["targets"],
    "additionalProperties": false
  },
  "annotations": {"readOnlyHint": false}
}
```

模型从同一帧的 `board.windows` 判断哪些是时钟，再传 `{"targets":["d1_1_1","d1_1_2"]}`。提交前逐个核对身份。提交后检查视图、显示帧和命中区均已移除，回传 `dismissal=verified`。点击和拖动不会使可见卡片永远失去编辑能力。手动放置锁定位置，遮挡、固定、输入焦点或显示状态不可靠时不会发放错误的引用。

### 例二　编辑现有卡片

1. 模型用最新窗口引用调用 `canvas_inspect`，参数形如 `{"plan":{"relation":"update","targets":["d1_1_1"]}}`。创建新内容可以传 `{"plan":{"goal":"live_time"}}`。对多行内容可另传 `draft` 预量行高和占地。
2. 从 `ai_nodes` 选择要修改的具体子节点。`canvas_apply` 的 `base_rev` 取本次检查的 `scene_rev`，还要带 `viewport_rev`、`catalog_rev` 和 `ops`。例如一条操作可以是 `{"kind":"patch","target":123,"set":{"text":"Home Kitchen","style":"strong"}}`。这里的 123 只是示例，必须换成本题收到的数字别名。
3. 批量修改会核对所有被选根。修改失败后只允许对原目标修正。空计划不能清空选中集合。草稿能放下不等于已经显示，最终要看 `last_commits`、`presentation` 和 `evidence`。

### 例三　Orbit 暴露能力，Canvas 管理界面

```json
{
  "name": "orbit_controls",
  "description": "List Orbit Canvas 0.3 prefabs, variants and any publicly bindable control ports. Read-only. Use canvas_layout for authorized layout changes.",
  "inputSchema": {"type": "object", "properties": {}, "additionalProperties": false},
  "annotations": {"readOnlyHint": true}
}
```

`orbit_controls({})` 在 WA 中给出 `tabA.page`、`tabA.address`、`tabA.back`、`tabA.forward`、`tabA.reload`、`tabA.stop`、`tabA.go`。WB 隐藏这些绑定名。两者都可以发现 `NavigationBar@2.0.0` 的 `daily`、`compact`、`reading`。模型请求切换阅读版时，传给系统 `canvas_layout` 的参数如下。

```json
{"version":"0.3","ref":"app/orbit/NavigationBar@2.0.0","variant":"reading"}
```

A/WA 还能自行组合节点并绑定到公开端口，B/WB 只能借预绑定组件连接应用业务。C/W 自主整窗与 S 外置实验不发布这两项查询。S 保留自己的绝对 VU 场景契约。模型拿不到真实地址栏草稿、网页正文、Cookie 和历史。预制件、布局回执和页面导航授权互相独立。

## 从工具描述到像素

1. [prepareRequest](../../src/conversation_context.cpp) 检查授权、目前成功显示的帧和可用空间，投影白板。每次正常决策都会更新快照与候选引用。内容来自窗口、检索或历史时按数据处理。
2. [discoverTools](../../src/conversation_mcp.cpp) 把内建提供方挂到[统一目录](../../src/capability_registry.hpp)。[MCP Host](../../src/mcp.hpp) 为每个提供方创建 Client，执行 `initialize`、`notifications/initialized` 与 `tools/list`。按工具名建立唯一归属，重名整组拒绝。
3. 模型端的 `tools[].function` 保留 `name`、`description`，把 `inputSchema` 映射为 `parameters`。DeepSeek 通过 HTTPS 返回 `tool_calls`。本地校验整批后，通过 `tools/call` 进入原生处理函数，取 `structuredContent`，按原调用 ID 追加 `role=tool`。同一题可以多次读不同服务。旧的强制分类入口仅在显式指定 `aios.canvas_policy=staged` 时使用。
4. [会话调度](../../src/conversation.cpp) 在写入前复查实时状态。同种并行创建、互不冲突的补丁或批量关闭可合并为单次事务，每个工具 ID 都有回执。含未知工具、混合读写或多种写入的批次在派发前拒绝。成功写入后只做显示验证和收尾，不能重放。独立网页计划单独结束。
5. 对未提交且允许修复的错误，模型收到诊断、剩余次数和受限工具，最多改稿三次。传输中断、授权失效和版本变化不提供新的写权限。单个传输完整但参数 JSON 损坏的 `canvas_inspect` 可以单独补发一次。损坏的内容不会作为工具结果加入历史。正常检查后恢复发现。单题期限 600 秒，三次调用和结果完全相同会停止。

协议固定采用 [MCP 2025-11-25 生命周期](https://modelcontextprotocol.io/specification/2025-11-25/basic/lifecycle) 和[工具接口](https://modelcontextprotocol.io/specification/2025-11-25/server/tools)的同步子集。产品通过进程内传输交换实际序列化的 JSON-RPC 2.0 消息。独立 stdio 对端只用于协议测试。工具调用不会启动宿主程序，也没有新增监听端口。当前只支持一个活动的原生应用布局提供方，尚未提供外部 MCP 安装、远程接入、资源订阅和跨服务写入事务。

## 系统调用与调试

MCP 调用留在来宾 `aios-protocol` 图形进程内，协议本身无需额外系统调用。Linux 6.18 下可分别跟踪 `read` 的 `drivers/input/evdev.c:evdev_read`、推理连接 `connect` 的 `net/socket.c:__sys_connect`、Core 本地消息的 `net/unix/af_unix.c:unix_seqpacket_sendmsg` 和帧缓冲 `write` 的 `drivers/video/fbdev/core/fb_chrdev.c:fb_write`。模型响应完成、事务提交、写帧成功是三个分别可查的时刻。

串口 `ai status` 能看到 `agent=mcp`、`catalogs`、`mcp_calls`、`last_requests`、`last_tools` 与 `last_commits`。合并同类操作后，模型工具调用数可大于本地事务数。用 `ai orbit status` 对照 `layout`、`displayed`、`actions`、`document` 与 `shown_document`。调试记录只保留固定状态和计数，不写入原始模型流、参数、凭据或推理过程。

## 复现

```powershell
.\AIOS.cmd build all
.\AIOS.cmd orbit-build all
.\AIOS.cmd test all
.\AIOS.cmd orbit-test all
.\AIOS.cmd test-mcp all
```

最后一项启动临时 WA/WB 来宾，用模拟 HTTPS 检验实际模型请求、工具回执、拒绝路径、画面变化和输入草稿隔离。可用 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/mcp_test.py x86_64 --mode WA --case guard` 单跑编辑边界。`--case malformed` 针对参数损坏，`--case navigation` 针对替换导航目标。真实模型需另行在独立测试机上提问。

有 Make 工具链的宿主可运行 `make test-mcp`，再用以下两条命令重建示例。

```sh
out/host/test-capabilities --describe > docs/learning/evidence/37-system-capabilities.json
out/host/test-orbit-mcp-tools --describe > docs/learning/evidence/37-orbit-capabilities.json
```

## 验收记录　2026-12-22

Windows 原生 Zig 构建了 x86-64 和 ARM64 的基础版与 Orbit 镜像。宿主协议、stdio 对端、Orbit A/B、Schema 一致性、原生画布事务以及 SSE 解析与恢复测试均通过。基础版和离线 Orbit C 在临时 QEMU 做独立回归，均已通过。本阶段 WA/WB 测试镜像为 x86-64 `c7bddc308591`、ARM64 `0ad53eecde7f`。另用 `tools/cross/context_test.py x86_64 --edit-only` 验证旧分阶段入口的拖动编辑、失效别名和关闭，结果通过。所有云端用例均使用合成白板和临时对象盘，测试后通过 `ai off` 核对 `cloud=off key=missing` 并关机。

**模拟 HTTPS**　默认模型入口在 x86-64、ARM64 上分别验证 WA 和 WB。检查控件、拒绝错误布局并纠正、拖动后原位改字和样式、保留浏览器输入草稿、同时创建和关闭两个时钟、拒绝混合批次、锁定重试目标、遮挡保护、收回共享、隔离损坏的检查参数。导航负例中，实际地址被替换为 `targetA`，模型尝试改成 `targetB` 后得到 `orbit_unapproved_target`，没有产生浏览操作。离线模拟无法判断模型会如何理解自然语言。

**真实 DeepSeek Flash**　以下为最终 x86-64 WA 镜像 `c7bddc308591` 的两个独立会话。开启高强度思考，真实模型自行决定工具和布局。每行都是一条独立用户指令。六次均只提交一次，`actions=0`、`document=0`、`shown_document=0`。本轮没有浏览公网网页。

| 分辨率与用户目标 | 模型请求数 | MCP 调用数 | 观察到的结果 |
| --- | ---: | ---: | --- |
| 1920×1080　查询控件，改成阅读版 | 4 | 3 | [布局已显示](evidence/37-reading.png)，收尾格式异常后只补写答复 |
| 读取现有布局，放一个带布局名副标题的时钟 | 5 | 6 | [显示 JST 和 Orbit layout: reading](evidence/37-clock.png)，首次参数不合法，修正后显示帧与提交修订同为 1 |
| `remove all clocks` | 3 | 4 | [只保留 Orbit](evidence/37-closed.png)，`dismissed_count=1`，`dismissal=verified` |
| 1280×800　`show me a recipe of huiguorou in chinese` | 7 | 6 | [中文回锅肉食谱](evidence/37-recipe.png)，模型做了五次只读试排，第一次写入通过 |
| `Change the title of the recipe to Home Kitchen and keep the steps as they are.` | 3 | 3 | [标题已更新](evidence/37-renamed.png)，五步正文和原位置保留，显示修订变为 2 |
| `remove the recipe` | 4 | 4 | [移除食谱](evidence/37-removed.png)，`dismissal=verified`，收尾格式异常后只补写答复 |

前两条英文原句分别为 `Check Orbit's available controls, then switch its toolbar to the reading preset. Do not navigate.` 和 `Check Orbit's current control layout and show me a clock beside Orbit, with its layout name as a subtitle.`

早期构建的一轮时钟任务曾返回 `args_json`，续问出现 `replay_blocked` 且无提交。脱敏记录没有保存原始错误参数，无法断言是哪一个调用。用单次损坏的 `canvas_inspect` 在旧版复现了一条同类故障。最终版本用四次模拟模型请求完成两次有效只读调用，损坏调用没有执行、泄漏参数或产生伪回执。真实模型最终成功仍发生过试排次数偏多、参数被拒和收尾格式问题。这里只记录样本，不能据此推算成功率。

未在 Mac UTM 或 ARM64 真实模型上复测。外部 MCP 服务、跨应用写入事务和时钟日历共用服务均未在本阶段交付。

后续[学习记录 38](38-selective-close.md)补充同一题多轮读取后关闭、点击待答提示和收尾重写的对照实验。
