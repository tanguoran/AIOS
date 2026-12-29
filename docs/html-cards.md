# Web 卡片第二步 · AI 直接编写 HTML、CSS 和 SVG

**v0.0.7 开发进度**　带 Orbit 的 Windows 开发镜像已接通通用卡片。模型设计界面，WebKit 负责排版，AIOS 负责授权、实例状态与结果核验。旧卡片继续按[第一版元素声明](learning/43-ai-web-cards.md)打开，首次启动自动升级旧版布局，无需手动迁移对象盘。Orbit 本身仍使用原生导航控件，下一项是 [Orbit 混合卡片](orbit.md#混合卡片验证)。

**本机业务绑定**　[完整数据模型与示例](local-services.md)包含日程、提醒、闹钟、秒表、联系人、手记、文稿、算式、世界时间与设备汇总。业务字段保存在 Core。读取过旧对象后，新建绑定卡片使用 `object_ref`。仅说明图使用 `unbound=true`。

## 先试一下

旧来宾正常关机后，双击已配置 DeepSeek 的 [AIOS.cmd](../AIOS.cmd) 进入 WA。按 `/` 输入下面两句。第一句让模型设计卡片，第二句改变同一张卡的外观。需要指定架构时，在 Windows 使用 `.\AIOS.cmd run aarch64 --orbit WA --deepseek`。

> make a resizable dark teal focus timer card with a live fifteen minute countdown and an animated circular progress ring with pause and reset buttons

> turn the ring orange and the background midnight blue and add a short motivational line without restarting the timer

| 真实 DeepSeek 创建 | 在原卡片上编辑 |
| --- | --- |
| [![青绿色倒计时](learning/evidence/44-timer.png)](learning/evidence/44-timer.png) | [![深蓝底橙色环](learning/evidence/44-timer-edited.png)](learning/evidence/44-timer-edited.png) |

上图来自隔离的 x86-64 WA 临时来宾。同一张卡从 14:57 走到 14:25，修订从 1 变为 2。新一轮生成的配色、尺寸、文案和控件安排可以不同。详见[实测与调试记录](learning/44-html-cards.md)。

## 实施顺序

1. 扩展现有 `system.canvas` 目录。`canvas_web_apply` 的创建和补丁允许携带 HTML 片段与样式表。复用窗口引用、尺寸、批处理、局部修改、撤权和反馈流程。`canvas_web_inspect` 只返回获准源文件与勾选 ID，不采集运行时 DOM。
   同批创建多个持久视图时，每项单列 `data` 数组。缺少初值的视图按已核验的控件依次列在 `data_required` 中。修复只放行被指出的字段或缺失的绑定，不授权改写其他业务值。见[能力全集](capabilities.md)和[双卡回归](../tools/cross/grid_test.py)。
2. 在每张卡已有的离线 WebView 中解析片段与样式。只把通过规则的节点和属性装入隔离的显示区域。内联 SVG、渐变、网格、响应式布局、CSS 动画和表单由 WebKit 处理。模型不能执行脚本或发起外部资源请求。
3. 由 WidgetSDK 将 `data-bind` 和 `data-action` 接到[系统对象服务](system-objects.md)。真实输入触发自动保存。仅声明控件不能修改已有业务值。整批试绘失败会保留旧画面，错误码回传 Agent 修正。
4. 在两种架构的独立临时来宾复核首帧、真实键鼠、尺寸变化、非法输入、跨卡隔离、恢复和旧格式兼容。单独用已授权的真实模型生成和编辑界面，检查实际像素及提交次数。

## 调用链与所有权

```mermaid
flowchart TD
    Q["用户提问"] --> A["L5 Agent · 读取本轮白板与 MCP 目录"]
    A --> I["canvas_web_inspect · 编辑前读获准源码与状态"]
    I --> A
    A --> T["canvas_web_apply · HTML / CSS / SVG 或旧元素声明"]
    T --> C["CardsHost · 引用、修订、视口与批次"]
    C --> W["离线 cards-runtime · 每卡一个 WPE WebView"]
    W --> D["WidgetSDK · 校验节点、样式与绑定"]
    D --> F["试绘 · 控件摘要、测量、带版本的像素"]
    F --> P{"整批通过？"}
    P -->|通过| S["Core · 事务保存视图和单独声明的新对象"]
    S --> V["L6 合成、写帧、更新命中与授权"]
    P -->|拒绝| R["保留旧画面、恢复状态、返回错误和修改建议"]
    V -->|实际显示回执| A
    R -->|原目标内修正| A
    U["实际键鼠"] --> V
    V -->|路由到当前控件| D
    D -->|真实输入| T["校验焦点、在途事件、字段与操作配对"]
    T --> G["L4 Core · 版本校验与自动保存"]
    A -->|明确指令| B["system.personal · 限定对象和字段"]
    B --> G
    G -->|仅投影已绑定字段| D
    G --> O[("SQLite · 来宾对象盘")]
    S --> O
```

- **模型**　每轮根据 `board.windows` 的 `format`、`ref`、`revision`、`bounds`、`user_actions` 和 `board.web_cards` 的可用空间作决定。工具参数仍为 JSON，`html` 和 `css` 两个字段承载实际界面。系统没有倒计时页或食谱页模板。自然语言交给模型。
- **窗口与交互**　[CardsHost](../orbit/card_manager.cpp) 持有当前源文档、勾选 ID、尺寸和生命周期。外框、格点、拖动、关闭和最大化由 [Canvas](../orbit/cards-host.hpp) 控制。每卡单独声明 `viewportVU`，内容从顶部开始，`bar_vu=0`。四角统一裁剪和命中。顶部中间可拖动，右上角的系统按钮悬浮，排版按 `controls_overlay_vu` 避让。最小内容区 16 × 9 VU。`resizable` 只控制缩放，不影响编辑、移动和关闭。
- **渲染与状态**　同一个 [cards-runtime](../orbit/cards-runtime.cpp) 宿主管理多个独立 WebView。WebKit 解析、布局、绘制并处理表单，[WidgetSDK](../orbit/widget-sdk.hpp) 承担绑定、局部更新和交互。勾选、输入、动画、计时、滚动不需要每次询问模型。独立 WebView 不承诺每卡独占一个操作系统进程。
- **业务写入**　[PersonalStore](../src/personal_store.cpp) 通过 `system.objects` 负责持久数据。备忘录、清单、计时、计数与视图定义分开保存。运行时键盘输入自动写回绑定字段。关闭只移除视图，删除记录需要额外的本机确认。没有业务绑定的输入框仍保留临时草稿语义。新建时把系统数据放入独立的 `data` 数组，HTML 只声明字段引用。已有记录用 `object_ref` 绑定，视图修改不能增加字段。独立的 `system_object_apply` 可在关窗后修改业务数据。

## 工具与最小示例

复用 `system.canvas` 的[现有工具定义](../src/web_card_tools.hpp)。当前目录运行在来宾进程内。新建时直接调用 `canvas_web_apply` 即可。下面是一个缩短的参数示例，实测图由模型独立生成。

```json
{
  "ops": [{
    "op": "create",
    "title": "专注",
    "viewportVU": {"w": 34, "h": 28},
    "resizable": true,
    "data": [{"kind":"timer","id":"t","value":900}],
    "html": "<section><svg viewBox='0 0 100 100'><circle cx='50' cy='50' r='44' fill='none' stroke='#54e3cf' stroke-width='6' data-bind='timer.progress' data-target='t'/></svg><b id='t' data-bind='timer.remaining'></b><button data-action='timer.toggle' data-target='t'>暂停或继续</button></section>",
    "css": "body{margin:0;background:#102b32;color:white}section{display:grid;place-items:center;gap:8px;padding:10px}svg,b{grid-area:1/1}svg{width:min(44vw,62vh)}b{font-size:24px}button{padding:6px 14px;border-radius:16px;border:none}"
  }]
}
```

编辑时先用 `canvas_web_inspect` 读取目标的源码和修订。`target` 必须取自本轮上下文，示例中的占位符不可复用。`edits` 按顺序在 HTML 源码上精确匹配，每次必须恰好匹配一处。`append_css` 按层叠顺序追加样式。也可以用 `html` 或 `css` 单独替换一份完整源码。同一字段不可同时替换和增量编辑。

```json
{
  "ops": [{
    "op": "patch",
    "target": "<本轮引用>",
    "revision": 1,
    "edits": [{"find": "</section>", "replace": "<small>专注当下</small></section>"}],
    "append_css": "body{background:#101936}circle{stroke:#ff962d}"
  }]
}
```

`layout` 修改 `at`、`viewportVU` 或 `mode`，`window` 最大化到系统顶栏下方，`widget` 还原。`patch` 和 `layout` 必须带当前 `revision`。`close` 只需 `op` 与 `target`，宿主会核对本轮白板快照和实际视图。也可用 `canvas_dismiss` 一次关闭多张 Web 卡片，即使白板上只有 Web 卡片也能使用。两种关闭方式都保留系统对象。当前每批最多 10 张，同一卡片只能出现一次。原生 Canvas 和 Web 卡片的写操作分开提交。

## 允许的表达与交互

[全部绑定、按键、单位和主题变量](capabilities.md#机器索引)按源码生成。卡片需要跟随深色模式时，可以用 `background:var(--aios-bg)`、`color:var(--aios-fg)`、`var(--aios-panel)`、`var(--aios-muted)`、`var(--aios-line)` 和 `var(--aios-accent)`。直接指定的配色不会被强制替换。系统设置开关仅由受信设置卡片提供。

[按键计算器](capabilities.md#交互卡片)把 `data-action="calculator.press"`、`data-target="q"`、`data-key="7"` 绑到按钮，显示同一字段 `q` 的表达式或结果。每次操作在本地生效，改 CSS 和重建投影不发送按键。

| 用途 | 声明 | 本机行为 |
| --- | --- | --- |
| 布局与视觉 | HTML 片段、内联样式、样式表、SVG 图形与渐变 | Flex、Grid、媒体查询、关键帧动画和滚动。`html`、`body`、`:root` 作用于卡片自身 |
| [手绘白板](capabilities.md#可擦写白板) | `<canvas id="pad" data-bind="drawing.surface"></canvas>`，新建时另给空的 `drawing` 字段 | 系统处理连续画笔、局部擦除、撤销、重做和自动保存。用 `data-target="pad"` 绑定工具按钮。尺寸使用 CSS，外框 `resizable=true` |
| 表单 | `input type="checkbox"`、文本框、`textarea`，均有唯一 `id` | 勾选自动保存，未绑定的文本草稿留在当前 WebView |
| 正文与条目 | `data-bind="memo.body"`、`data-bind="check.label"` | 初值单独放入 `data` 数组里的 `value`。条目编辑框的 `data-target` 指向复选框 ID。详见[业务绑定示例](system-objects.md#例子) |
| 进度 | `checks.done`、`checks.total`、`checks.percent` | 用 `data-bind` 更新文字或进度条，百分比也可驱动 SVG 路径 |
| 时钟与日期 | `data-bind="clock"` 或 `data-bind="date"` 配合 `data-zone="America/New_York"` | 默认东京，命名时区按本机时区表处理夏令时。时钟也可单独用 `data-offset` 指定相对 UTC 的固定分钟数，范围 −720 到 840 |
| 日历与提醒 | `event.label`、`event.start`、`event.end`、`reminder.at`、`alarm.at` | 用 `data-target` 指向业务字段。时间可配 `data-format="date"` 或 `data-format="hm"`。复选框绑定 `reminder.done` 或 `alarm.enabled` |
| 秒表 | `stopwatch.elapsed_ms`、`stopwatch.state`、`stopwatch.running`、`stopwatch.lap_count`、`stopwatch.lap_durations_ms`、`stopwatch.laps_ms` | 每一圈的用时用 `lap_durations_ms`，到该圈为止的累计时间用 `laps_ms`。均按顺序输出带圈号的多行文字，用 `white-space:pre-wrap` 保留换行。按钮用 `data-action` 绑定 `stopwatch.start`、`stopwatch.pause`、`stopwatch.lap` 或 `stopwatch.reset` |
| 状态与重复规则 | `stopwatch.state`、`alarm.repeat`、`event.repeat`、`reminder.repeat` | 使用 `data-format="zh"` 或 `data-format="en"` 显示本地化名称。省略格式保留原始枚举。秒表有 `idle`、`running`、`paused` 三个状态，`weekdays` 表示周一至周五 |
| 开关状态文字 | `event.all_day`、`reminder.all_day`、`reminder.done`、`reminder.overdue`、`alarm.enabled`、`stopwatch.running` | 可给只读文字同时指定 `data-true` 和 `data-false`。用本次界面的语言，例如 `<span data-bind="stopwatch.running" data-target="w" data-true="计时中" data-false="已停止"></span>`。不接受单边标签和输入控件上的标签。缺失或撤权时不显示假值 |
| 通讯录、手记和文稿 | `contact.name`、`contact.email`、`journal.body`、`document.body` 等 | 可编辑字段通过真实输入更新。每个卡片只收到已绑定属性。见[本机服务](local-services.md)和[绑定表](../src/service_bindings.hpp) |
| 计算和系统信息 | `calculator.expression`、`calculator.result`、`device.cpu_percent`、`device.available_mib` 等 | 计算器由 Core 解析表达式。按键用 `calculator.press`，在 `data-key` 中声明单个键值。设备汇总不使用 `data-target`，无需创建对象 |
| 倒计时 | `timer.remaining`、`timer.progress` | Core 创建时开始，时长由 `data` 声明，1 到 86400 秒。圆环、路径、矩形可用 `data-target` 关联计时器 |
| 持久计数 | `counter.value` | Core 管理整数状态，初值由 `data` 声明，范围 −999999 到 999999 |
| 用户动作 | `button` 的 `data-action` 和 `data-target` | `timer.toggle`、`timer.reset`、`counter.increment`、`counter.decrement`、`counter.reset` |
| 兼容旧保存按钮 | `<button data-action="progress.save"></button>` | 至少一个复选框，每卡最多一个入口。复核自动保存结果，新卡无须提供 |

同一卡片内的 ID 唯一，长度 1 到 32，字符集为 ASCII 字母、数字、下划线和短横线。不同卡片可以重用同名 ID。仅改 CSS 时保留原控件树，结构变化时复用仍匹配的输入节点。已建字段以 Core 数据为准，修改声明中的初值或暂时去掉控件都不会改写业务数据。重新绑定原 ID 可取回值，临时草稿在关闭后丢弃。新写入的 HTML 不需要 `data-seconds` 或 `data-value`。系统仅在迁入旧进度时读取这些历史默认值。按钮声明的动作只授权给相应的目标字段。

兼容格式 `elements` 的 `check`、`countdown`、`counter` 节点也按 `id` 绑定。例如 `{"kind":"countdown","id":"t"}` 引用 `data` 中的 `{"kind":"timer","id":"t","value":300}`。旧存档中的条目 `text`、计时 `seconds` 和计数 `value` 只供一次迁移。新视图不再重复保存这些值，`changes` 不能改业务字段。`meter` 的百分比是图形参数，仍可用 `value`。

## 本地校验和失败处理

1. [文档契约](../src/web_card.hpp)检查字段、类型和长度。标题不超过 96 个 UTF-8 字节，序列化文档不超过 12 KiB。每张卡最多 256 个元素、20 层嵌套、64 个绑定节点和 128 条 CSS 规则。首批 HTML 与旧版 `elements` 不能在同一文档混写。
2. [离线解析器](../orbit/widget-markup.hpp)用 WebKit 的 [template](https://html.spec.whatwg.org/multipage/scripting.html#the-template-element) 解析惰性片段，按标签、属性、命名空间、绑定类型和目标重建节点。用 [CSSStyleSheet](https://developer.mozilla.org/en-US/docs/Web/API/CSSStyleSheet/replaceSync) 解析样式。浏览器会忽略部分无效 CSS 声明，系统没有逐属性校验所有视觉效果。
3. 受检节点装入卡片自己的 [Shadow DOM](https://developer.mozilla.org/en-US/docs/Web/API/Web_components/Using_shadow_DOM)。外层服务保留离线网络环境、[内容安全策略](https://developer.mozilla.org/en-US/docs/Web/HTTP/Reference/Headers/Content-Security-Policy)、导航拦截与权限拒绝。脚本来自随镜像交付的 SDK。模型提供的文档通过独立参数传入，禁止模型脚本、事件属性、外部资源、嵌套网页和表单提交。SVG 仅允许本卡片的 `url(#id)` 引用。
4. 多卡试绘保留上一次提交的像素。每项均须收到匹配版本的绑定、测量与图像帧。对已绑定对象、命名时区或设备状态的视图，试绘通过后还需把当前状态投影到控件，等待新版本的测量与对应图像。写帧成功再发布命中与回执。若业务已经落盘，后续画面无法核实时返回 `projection_unconfirmed`，保留已存记录，不能重做写入。落盘前失败时撤销未发布的新卡，恢复原卡状态，回执携带固定错误码、失败项序号和修改提示。若在遍历标签或属性时失败，`element_index` 指向解析后按前序遍历的元素序号，`attribute_index` 指向该元素的属性序号，二者都从 0 开始。只回传有界整数，避免回显原始值。允许原范围内最多四次提交尝试，成功后不重放写入。`verified` 说明这一版已显示，视觉效果和业务写入另验。新建或修改卡片时，单个绑定动态图形超出视口会返回 `invalid_graphic_bounds`、`viewport_px` 和 `graphic_px`，供模型按实测尺寸调整。长文与多项清单仍可滚动。
5. `canvas_web_inspect` 不采集运行时 DOM、手输内容、截图或 Orbit 网页。`system_objects_list` 允许查询获准对象的类型和状态，不返回备忘录正文或条目文字。撤销端口后移除业务投影，已发给模型的内容不会被撤回。

## 交付边界

继续使用 WPE WebKit 和现有窗口合成路径。HTML 片段服务不继承 Orbit 的会话、网络与网页读取权限。原生应用能力、控件预制件和工具目录保持独立。手绘控件的 Canvas 2D 代码只来自镜像自带的 [WidgetSDK](../orbit/widget-drawing.hpp)。模型不能提交 JavaScript、调用任意绘图脚本、加载外部网页或安装第三方代码。
