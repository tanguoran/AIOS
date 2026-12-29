# 个人对象服务与基础字段

**v0.0.7 开发版，基础镜像与 Orbit 共用。** 备忘录、清单项、计时器和计数器由来宾的 `aios-core` 管理。没有模型、WebKit 或任何打开的卡片时，也能创建记录、修改计时状态并在重启后找回。Orbit 镜像额外提供[可编辑的 WebView](html-cards.md)。删除本机记录始终需要在系统界面单独确认。见[无界面与有界面两条路径的实测](learning/46-personal-core.md)。

本文以最早接入的四种字段说明生命周期。现在同一对象库已接入 13 种字段，包括[可擦写白板](capabilities.md#可擦写白板)。日程与重复规则、提醒、闹钟、秒表、通讯录、手记、文稿和计算器的动作及 UI 端口见[本机服务](local-services.md)。`F4` 查看通知，`F5` 在本机查找、查看、重开或申请删除对象。

## 在 Windows 上试用

当前来宾若已开启，请先正常关机。双击已配置 DeepSeek 的 [AIOS.cmd](../AIOS.cmd) 进入新版 WA。按 `/` 提问。以下步骤便于区分界面、业务数据和模型各自承担的工作。

1. 输入 `make an editable checklist named Weekend with umbrella, tickets and camera, plus a separate five minute timer`。手动改第一项，勾选它，记下计时器读数。
2. 点清单右上角的 ×，输入 `change the second item in my saved Weekend list to train tickets without opening it`。清单应保持关闭。按 `F3`，检查第二项和手改的第一项。可对照[真实模型关窗后修改和离线恢复](learning/46-personal-core.md#先关窗改清单最后断开模型)。
3. 保持两张卡可见，正常关机后用同一入口启动。查看保存的清单和剩余时间。不同架构或不同模式的虚拟机各有自己的对象盘。也可以先让 AI 在后台计时，稍后再画界面。参见[真实 ARM64 计时器实测](learning/46-personal-core.md#从没有界面的对象开始)。
4. 如果要测试删除，输入 `delete the saved Weekend list from this device`，核对系统确认框里的标题和受影响内容。按 `Esc` 可以取消，关闭视图不会触发此操作。

## 在基础镜像离线验证

运行 `.\AIOS.cmd run --base --terminal`。在启动终端对应的来宾第一串口的 `AIOS >` 里输入这些命令，`KEY` 换成第一条命令返回的 24 位本机对象键。`objects` 走受限的系统调试入口，不触发推理。使用真实对象盘时，这些操作也会持久保存。

```text
objects create timer 600
objects info KEY
objects timer.pause KEY
objects info KEY
objects timer.start KEY
objects list
```

同一入口还支持 `objects create memo`、`objects create check`、`objects create counter`。串口只创建空文本、空条目、数值和时长，不显示正文或条目文字。`objects info KEY FIELD` 可以观察复合对象中指定的计时器。`objects delete KEY` 只申请删除。`objects open KEY` 在没有卡片显示器的基础版会返回 `no_renderer`，不影响对象。

## 谁拥有数据

```mermaid
flowchart TD
    user["用户"] -->|明确要求| model["L5 Agent · 理解任务、设计界面"]
    model -->|HTML / CSS / SVG 和绑定| canvas["system.canvas · 视图操作"]
    model -->|列出、创建或修改对象| personal["system.personal · 按轮引用"]
    user -->|真实键鼠| input["L6 · 焦点、命中、当前视图代次"]
    canvas --> host["CardsHost · 在整批试绘后提交"]
    input --> host
    view["每卡一个离线 WPE WebView"] -->|受检键鼠事件| host
    personal --> bridge["PersonalClient · 引用、修订和本地确认"]
    serial["第一串口 · objects 调试命令"] --> bridge
    host --> bridge
    bridge -->|system.objects IPC| core["L4 Core · PersonalStore"]
    core --> db[("来宾对象盘 SQLite")]
    db -->|本机状态| core
    core -->|读取结果或提交回执| bridge
    bridge -->|PersonalViews 可选接口| host
    host -->|只投影本卡绑定的字段| view
    bridge -->|限定字段和回执| model
    personal -->|request_delete| modal["本机系统确认框"]
    user -->|点击确认删除| modal
    modal -->|单次凭据| core
```

| 组件 | 负责 | 不拥有 |
| --- | --- | --- |
| [L5 和 MCP 目录](../src/conversation_mcp.cpp) | 按任务选择工具，设计和调整控件，按用户明确要求操作数据 | 数据库、持久对象键、删除确认凭据 |
| [PersonalClient](../src/personal_client.cpp) | 把本轮引用映射到本机键和修订，校验模型参数，协调系统确认和可选的视图刷新 | WebKit 依赖、业务真值 |
| [CardsHost](../orbit/card_manager.cpp) 与[视图适配器](../orbit/card_services.cpp) | 管理几何、显示代次、键鼠焦点和控件绑定，只把当前需要的字段投影到 WebView | 数据库访问权、计时规则 |
| [WidgetSDK](../orbit/widget-sdk.hpp) 与[离线 WebView](../orbit/cards-runtime.cpp) | 布局、滚动、动画、普通输入草稿，显示 Core 发来的数据 | SQL、文件、业务口令、后台计时状态 |
| [Core](../src/core.cpp) 与 [PersonalStore](../src/personal_store.cpp) | 以调用者 UID 区分所有者，检查字段类型与数据版本，事务落盘，核对删除决定 | HTML 布局、业务意图推断、模型密钥 |

来宾内 `/data/objects/personal.sqlite3` 与普通对象共用持久盘目录。不同架构和运行模式使用不同对象盘，不会自动同步。基础版和 Orbit 共用 [C++ 类型与校验](../src/personal_data.hpp)以及 [SQLite 实现](../src/personal_store.cpp)。数据库仅由 `aios-core` 打开，普通卡片和模型都不能直接提交 SQL。

`system.personal` 是进程内 MCP 目录名。`system.objects` 是来宾内 Unix 域套接字上的 Core 能力名。两者之间经 [PersonalClient::service](../src/personal_client.cpp)、[CoreClient::personal](../src/canvas_core.hpp)、[服务端](../src/server.cpp) 到 `Core::dispatch`。服务端核对对端 UID 1000、`/usr/bin/aios-protocol` 的可执行文件身份和进程存活状态。第一串口也要经过此受信进程，不接受原始 JSON 或确认票据。基础版不挂载 WebKit，仍有该进程负责本机交互。

| 表 | 键与数据 | 生命周期 |
| --- | --- | --- |
| `objects` | `owner, oid`，业务标题、数据修订、最近修改时间 | 独立于窗口，可以先创建无界面对象 |
| `properties` | `owner, oid, field`，类型、顺序 `ordinal`、正文、条目文字与勾选、截止时间或剩余毫秒、计数 | 初次建立时写入初值，换肤或移除控件保留字段 |
| `views` | `owner, oid`，声明源码、普通窗口几何、最大化、是否展开 | 每个对象当前最多一份视图定义。关闭保留定义并标为隐藏 |
| `schedules`、`completed_reminders` | 日程规则、时区、各次完成日 | 服务根据查询范围展开，完成不删除定义 |
| `entries`、`contacts`、`watches`、`laps` | 文本、算式、联系人、秒表与分圈 | 本机对象数据，经授权按字段投影 |
| `pending`、`notices` | 下次触发与到期实例 | 后台调度，通知可独立处理 |

Core 在创建事务内生成对象键。模型只得到短期引用。视图修订随源码或布局改变，数据修订随写入或新增字段改变。改控件文案、换肤、只显示部分字段不会改变业务标题、清单顺序或截止时间。声明不存在的 ID 或把已有 ID 改成另一种类型都会被拒绝。移除控件不删字段。普通展示卡和未绑定的输入框没有个人对象，不承诺重启恢复。

## 操作与授权

[业务工具定义](../src/personal_tools.hpp)和[视图工具定义](../src/web_card_tools.hpp)分别生成，见[模拟 HTTPS 实际收到的四份工具定义](learning/evidence/46-tools.json)。没有对外开启 MCP 端口。当前会话必须允许分享白板上下文并有完整帧。限制共享、撤销或确认待决时不开放写操作。基础镜像无需 WebKit 即可使用 `system.personal`，目录中省略 `open` 和卡片引用筛选。模型按用户明确意图选择能力，Core 校验调用身份、目标、修订与取值。是否符合用户原意仍由模型判断，删除另有本机硬性确认。

| 工具 | 使用方法 | 本机结果 |
| --- | --- | --- |
| `system_objects_list` | 可按 `kind`、`offset` 查找，或只传当前卡片 `target` | 每页至多 10 项，返回本轮 `object_ref`、标题、是否有视图、是否打开、类型和可共享状态 |
| `system_object_apply` | `create` 创建后台记录，`add` 追加字段，按类型修改现有值，`open` 重开已存视图，`request_delete` 申请删除 | 数据变更和视图呈现分开报告，等待确认时 `deleted=false` |
| `canvas_web_apply` | 创建、编辑、布局或关闭视图。创建有数据的新卡时单独给出 `data`。绑定已有对象用 `object_ref` | 先试绘，后提交。`patch` 和绑定已有对象时禁止顺带写入 `data` |
| `canvas_web_inspect` | 指定本轮视图引用 | 只读源码、视口、修订、勾选 ID，不返回运行时 DOM 或手输正文 |
| `canvas_dismiss` | 当前视图引用，可批量关闭 Web 卡片 | 解除视图绑定，保留对象 |

清单项按首次建立的业务顺序排列，新增项追加在末尾。`system_objects_list` 的 `state.check_order` 给出有序的字段 ID，关窗后仍可按序号定位。视图声明顺序或显示子集不同时另有 `view_check_order`，它描述控件的声明顺序，CSS 还可能改变实际位置。不能靠 JSON 对象的键顺序判断“第二项”。

`system_object_apply` 创建记录时提供 `title` 和 `data`。给已有对象追加字段时提供本轮 `object_ref` 与 `data`。新建单个字段也可用 `kind`、`field`、`value` 代替数组。修改已有字段要提供本轮 `object_ref` 和目标 `field`，引用绑定数据修订，用户在此期间修改会使旧引用失效。每次业务写入单独提交，不能和另一写入或查询混批。`open` 与 `request_delete` 只需 `action` 和 `object_ref`。

| 字段 | 可用动作 | 行为 |
| --- | --- | --- |
| `memo` | `memo.set`、`memo.append` | 单份正文最多 4096 个 UTF-8 字节。追加由 Core 合并，模型不必取得旧正文 |
| `check` | `check.set`、`check.rename` | 布尔勾选与单行文字分开更新。文字最多 512 个 UTF-8 字节 |
| `timer` | `timer.set`、`timer.pause`、`timer.start`、`timer.reset` | 设置 1 到 86400 秒后开始。暂停保存剩余毫秒，复位回设定时长并暂停。真实按钮另可绑定 `timer.toggle` |
| `counter` | `counter.increment`、`counter.decrement`、`counter.reset` | 范围 −999999 到 999999，复位到初始值 |

模型可以看到标题、获准的界面源码和字段 ID、勾选值、计数及计时状态。手输正文和条目文字只送回本机界面。不要把私有信息放进标题、占位符、HTML 或 CSS。用户在问题里主动发给云端的文字、模型当轮生成的初值和修改参数已经属于那次对话。它们与本机后续手输的内容有不同边界。

## 例子

以下为接口示意。实际 UI 由模型设计，用户不需要写 JSON。用 `canvas_web_apply` 一次创建带备忘录和可编辑清单的卡片。

```json
{
  "ops": [{
    "op": "create",
    "title": "出发前",
    "viewportVU": {"w": 38, "h": 28},
    "resizable": true,
    "html": "<section><h2>出发前</h2><textarea id='m' data-bind='memo.body'></textarea><div><input type='checkbox' id='a'><input id='editA' data-bind='check.label' data-target='a'></div></section>",
    "css": "body{background:#eff6ee;color:#26442e;padding:16px}textarea{width:100%}div{display:flex;gap:8px;margin-top:12px}",
    "data": [
      {"id": "m", "kind": "memo", "value": "检查天气"},
      {"id": "a", "kind": "check", "value": "带上雨伞", "checked": false}
    ]
  }]
}
```

输入框 `editA` 指向复选框字段 `a`。替换成 `<span data-bind="check.label" data-target="a"></span>` 即可只读展示。更换外观继续用 `a` 与 `m`。`data` 只交给系统服务，存入视图的源码不含这个数组。WebView 报告的是 `[kind, id]` 和操作目标，不提供业务初值。新对象的所有业务绑定必须与显式数据声明一一对应。旧版 `initial` 不再用于新请求，已保存的视图和数据无须改写。无绑定的 `input` 和 `textarea` 仍是临时草稿。

兼容的 `elements` 格式也仅需在控件上写 `kind` 和 `id`。计时长度、计数和勾选文字只在 `data` 中声明。迁入旧记录时 Core 会核对旧存档，已有数据库对象优先使用保存的字段。

收到明确追加指令后，先按 `kind=memo` 查询或按当前卡片查找，再用 `system_object_apply`。下例的引用只作位置示意。

```json
{"action":"memo.append","object_ref":"<本轮对象引用>","field":"m","value":"\n检查门窗"}
```

也可让同一工具只创建后台计时器，不启动 WebView。

```json
{"action":"create","title":"休息","kind":"timer","field":"t","value":600}
```

给该对象增加一个已完成的清单项和一个计数器，分别保留它们的业务类型。

```json
{"action":"add","object_ref":"<本轮对象引用>","data":[
  {"kind":"check","id":"tea","value":"泡茶","checked":true},
  {"kind":"counter","id":"cups","value":1}
]}
```

之后可以用新一轮查询得到的 `object_ref` 调用 `canvas_web_apply` 的 `create`，只绑定 `id="t" data-bind="timer.remaining"`。这样 WebView 只会收到计时器状态，清单和计数器仍独立存在。有既存视图时优先用 `open`。同一对象当前不能同时打开两个视图。

## 保存、重启与删除

- **自动保存**　按键或勾选通过当前 WebView 的可信事件送到宿主，宿主按焦点、视图代次、真实输入是否在途、动作与字段配对、授权和事件序号检查。Core 成功提交后回送最新投影。旧卡片保留的 `progress.save` 按钮只复核本机保存结果。重新排版、预览、恢复和每秒刷新不重放业务动作。
- **计时**　Core 保存实时时钟截止点，读取时求差并将余量限制在 0 到设定时长。界面每秒更新投影，无逐秒写盘。关窗不暂停，关机期间经过的时间计入走时。暂停的对象保持暂停。运行中到点会在顶栏短暂提示，关机期间到期的条目只入 [F4 列表](local-services.md#本机时间与通知)。目前无声音、关机唤醒和跨设备同步。改动系统时钟会影响运行中的倒计时。
- **启动**　正常关机或重启时 Core 先关闭数据库，init 同步并将对象盘切为只读。[恢复桌面](learning/49-desktop-restore.md)时，支持 WebView 的镜像从 `views` 读取关机前标为展开的业务视图，与 `system.desktop` 中的纯展示卡片合并，按可用显示区重建并重新授权。已关闭的视图保持隐藏。按 `F3` 可打开最近关闭、仍有定义的对象，也可用自然语言指定重开。旧格式显式保存的进度在按键打开旧记录时迁入，旧记录不会替代已存在的数据库对象。
- **删除**　请求只弹系统确认框。系统显示业务标题与受影响字段数量，只有本机确认按钮能通过。Esc 取消，Enter 不确认。Core 核对所有者、对象、修订、60 秒时效与单次凭据。确认后删除该对象及其全部字段与视图，旧进度副本也一并退役。删除单一条目和删除整份对象需明确区分，当前接口只支持后者。
- **失败**　先完成 WPE 试绘再用一次 SQLite 事务提交整批视图与新增字段，不让数据库锁跨越试绘。数据上限为每对象 64 个字段、其中最多 4 个 `memo` 字段，序列化状态最多 44 KiB，视图源码最多 12 KiB。旧版本冲突、超限、同一 ID 换类型会拒绝。存储结果未知时不自动重放。数据库提交成功与实际屏幕显示成功分别核验。

## 构建和调试

在 Windows 依次运行 `.\AIOS.cmd build all` 和 `.\AIOS.cmd orbit-build all`。用 `.\AIOS.cmd test-objects all` 在两种架构的临时机验证基础版、旧存档和 WA/WB 的界面操作。只需本机 x86-64 和 WA 时使用 `.\AIOS.cmd test-objects x86_64 --mode WA`。都无需真实密钥。

[构建脚本](../tools/sqlite_source.py)固定 [SQLite 官方 amalgamation](https://www.sqlite.org/download.html) 3.55.0 并校验 SHA3-256。依照 [SQLite 编译说明](https://www.sqlite.org/howtocompile.html)把 `sqlite3.c` 静态链接到基础和 Orbit 的来宾 Core。Windows 使用 [Zig](../tools/cross/sqlite_guest.py)，Lima 基础版使用 [Buildroot 包](../package/aios-core/aios-core.mk)，Orbit 使用 [Build.mk](../orbit/Build.mk)。数据库表由 `PRAGMA user_version` 管理，v2 在同一事务内按旧库的插入顺序补齐 `ordinal`，按对象建立唯一索引。使用外键、严格类型和[事务](https://www.sqlite.org/lang_transaction.html)。 [v3](../src/service_schema.hpp) 追加类型表和通知队列，按原截止时间导入运行中的计时器。v4 调整旧视图的外框高度。v5 增加画板及其笔迹表，事务内刷新字段索引视图。已升级数据盘请使用支持 v5 的镜像，旧版只识别 v4 及以下。

### 手绘白板的所有权与恢复

`drawing` 只能以空字符串创建。模型布置纸张和工具栏，可引用已授权对象重新设计界面。`drawing.surface` 是受控的画板编辑器。它将鼠标位置换算成纸面坐标，先在卡片内显示连续笔迹，松手后才提交一条 `drawing.stroke`。撤销、重做、清空都通过本机手势提交。一次动作对应一次对象修订。处于历史位置时重新落笔，只替换该画板之后的重做分支。

`drawings` 保存当前游标、末尾和分支序号。`drawing_steps` 保存每笔路径、工具、线宽和纸面范围。橡皮按走过的区域去掉墨迹，背景由卡片 CSS 单独绘制。清空记录一个新的可见起点，撤销可回到清空前。卡片缩放时用同一比例映射两个方向，不改写坐标。

常规对象读取只返回画板的游标和范围。重开时由当前版本的受信视图按需分页读取已提交笔迹。撤销隐藏的内容和重做分支均不可由页面读取。模型只收到字段 ID 和可用手势。桌面恢复保存对象引用，业务内容只在来宾本机数据库内。`F3` 重开最近关闭的视图，`F5` 在资料库的「画板」分类里找到画作。

排查落笔问题时，先看 `canvas_web_inspect` 的源码是否有绑定的画布和对应按钮。再看[输入路由](../orbit/cards-host.hpp)是否把纸内按下交给编辑器，越过卡片边缘释放时是否结束笔画。[WidgetSDK](../orbit/widget-drawing.hpp)在同一张 Canvas 2D 画布上做增量预览，松手后只重画受影响区域。它请求适合 CPU 的缓冲，避免 ARM64 软件仿真下跨画布复制引发首笔卡顿。若笔迹在松手后消失，核对[提交与回执](../orbit/card_services.cpp)及[画板事务](../src/service_drawing.hpp)的修订。`Esc` 取消不会增加修订，完成的一笔应恰好增加一次。

第一串口可执行 `ai canvas cards` 查看视图修订、对象修订、计时余量和确认状态。`ai canvas cards list` 只供本机调试，`ai canvas cards open KEY` 打开，`ai canvas cards delete KEY` 仍需系统确认。`ai canvas cards revoke` 撤销端口与投影，`ai canvas cards enable` 重新读取。不要把稳定键、数据库文件、手输正文或运行时凭据写入测试记录。

下一步考虑清单顺序变更、多视图同步和重复事件的单次例外。沿用服务数据、修订、授权、离线与重启规则。
