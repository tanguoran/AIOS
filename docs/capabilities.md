# AIOS 系统应用与 Core 能力全集

这份清单按实现列出 v0.0.7 开发线的全部注册项，包含基础版与 Orbit、不同接入模式和运行状态的并集。新增 App、能力、字段、端口或权限时，代码和本文必须在同一次变更中更新。

| 要查什么 | 入口 | 数量如何理解 |
| --- | --- | --- |
| 哪些操作跨进程进入 Core | [Core 注册表](#core-注册表) | 20 个 IPC 入口，部分只在相应构建中存在 |
| 模型能申请什么 | [模型工具](#模型工具) | 6 个进程内 MCP 提供方，合计 22 个函数 |
| 日历、计算器等能做什么 | [本机系统应用](#本机系统应用) | 12 类持久字段，29 个字段与通知动作，另有 4 个对象管理动作 |
| 点一下会改动什么 | [设置](#设置)、[交互卡片](#交互卡片) | 3 个用户开关、2 个状态项。卡片的字段、事件和键值单独绑定 |
| AI 能画到多细 | [画布和浏览器](#画布和浏览器) | 分清原生场景、WebView 表达、App 布局和浏览业务 |
| 程序坞怎样启动桌面软件 | [程序坞和原生 Linux 窗口](#程序坞和原生-linux-窗口) | 兼容实验镜像有两个独立 Linux 入口。应用没有注册 MCP 函数 |
| 逐项核对源码里的枚举 | [机器索引](#机器索引) | 覆盖动作、字段、单位、控件、标签、预制件和端口 |
| 新能力如何登记 | [更新流程](#更新流程) | 先写语义和边界，再生成索引并运行检查 |

**这些数字不能相加。** 例如用户点计算器的 7，WebView 产生 `calculator.press`，本地核对卡片、字段和键值，经 `system.objects` 的 `action` 写入 SQLite，投影更新结果。模型只在生成或编辑界面时需要 `canvas_web_apply`。这一条链路含界面、事件、IPC 和业务动作，只有一个业务写入。

## Core 注册表

[Core 注册与分派](../src/core.cpp)按实际客户端身份检查调用。来宾中的 `user` 允许 UID 0 和 1000，`admin` 只允许 UID 0，`guest` 仅在来宾允许 0 和 1000。`runtime` 需要验证过的 UID 1000 图形运行时，`guest_runtime` 还限定真实来宾。非来宾测试另允许同有效 UID 调用 `user` 和 `runtime`。目录里看得到名字仍要逐次核权。

| IPC 名称 | 访问级别 | 实际操作和限制 |
| --- | --- | --- |
| `capability.list` | user | 列出当前构建登记的名称，过滤运行时专用项。结果不代表已取得写权限 |
| `system.status` | user | 返回 Core PID、调用 UID、订阅数和基础存储是否就绪 |
| `admin.stats` | admin | 管理员统计入口，目前与状态读取共用实现 |
| `event.subscribe`、`event.unsubscribe` | user | 开关当前连接的事件订阅。基础对象写入成功后可收到 `object.changed` 的键和修订 |
| `object.put`、`object.get`、`object.list` | user | 按所有者写入、读取、列出基础键值对象。与下方业务数据库分开 |
| `clock.alarm.get`、`clock.alarm.set` | runtime | 早期工作日闹钟的读写，写入校验预期修订。多条闹钟使用下方 `alarm` 字段 |
| `canvas.prefab.save`、`canvas.prefab.load` | guest_runtime | 保存、恢复经本地确认和校验的预制件定义。恢复时重绑，模板不带运行时授权 |
| `session.check_shell` | guest_runtime | 核验指定 PID 是否为来宾 Shell，不执行命令 |
| `system.reboot`、`system.poweroff` | guest | 来宾重启或关机，未注册为模型工具 |
| `system.objects` | guest_runtime | 结构化业务、视图持久化、日程、通知、设备和计算，见下表 |
| `system.settings` | guest_runtime | `get` 读偏好与当前设备状态，`set` 按所有者和预期修订改一个开关。受信 UI 提交 |
| `system.desktop` | guest_runtime | 基础版和 Orbit 版。按 UID 读写本机内容卡片快照和程序坞偏好。仅受信 Canvas 运行时调用，不对模型、Shell 或 WebView 开放 |
| `widget.progress` | guest_runtime | Web 卡片构建。`bind`、`list`、`load`、`save`、`revoke` 管理旧版进度绑定和存取 |
| `web.access` | guest_runtime | Orbit 构建。`discover`、`bind`、`relayout`、`reserve`、`revoke` 管理浏览权限。`open`、`navigate`、`back`、`forward`、`reload`、`stop` 依会话和动作授权执行 |

### system.desktop 的所有子操作

`read` 按分区和字节偏移分片读取，`write` 传分区、偏移、总字节数和本片内容。内容卡片每片最多 40 KiB，每个内容分区最多 4 MiB，末片通过版本和结构检查后才替换。原生 `native` 保存声明和局部交互状态，`web` 保存纯展示定义、层次、位置和已绑定对象的本地引用。业务值由 `system.objects` 重新读取。设置面板、网页会话、模型历史和授权均不进入桌面记录。[桌面恢复回归](learning/49-desktop-restore.md)用独立临时对象盘关机再启动，核对可见卡片、已关闭项和业务修订。

程序坞的 `dock` 分区单独使用 `dock_preferences` 表，读写偏移必须为 0，单次最多 512 字节。版本 1 的 `items` 恰好一项。其 `pins` 按顺序保存去重的已知入口 ID，`auto` 为离开后自动收起的布尔值。Core 拒绝未知 ID、额外字段和程序路径。偏好不启动应用，不恢复进程和窗口内容。

### system.objects 的所有子操作

[PersonalStore](../src/personal_store.cpp)从客户端取所有者，检查对象、修订、动作、字段和大小。下表 27 项是本地 IPC 请求中的 `op`，模型没有通用 IPC 透传工具。

| 范围 | 子操作 | 数据与结果 |
| --- | --- | --- |
| 本地查询 | `clock`、`calculate`、`device` | 时区日历信息、计算与单位换算、来宾设备采样 |
| 日程 | `agenda`、`notifications`、`inbox` | 查询投影、通知统计、本地到期列表和日历面板。最后一项可包含仅在本机展示的标签 |
| 索引 | `list`、`search`、`resume`、`recent` | 列出对象、在本机搜正文、枚举应恢复的视图、找最近收起的视图 |
| 单个对象 | `read`、`summary`、`inspect`、`load` | 本地状态、带标题的摘要、受限视图投影、附定义和几何的恢复数据。可外发字段还需经过上下文过滤 |
| 业务写入 | `create`、`add`、`action` | 新建对象、追加字段、按白名单修改字段或通知。重复和过期引用受检 |
| 批量视图 | `begin`、`stage`、`hide`、`finish`、`discard` | 开始批次、暂存视图、暂存隐藏、同一事务提交或丢弃。最多 10 项，同一目标不能重复 |
| 窗口状态 | `geometry`、`close` | 更新视图位置、尺寸、最大化或关闭状态，保留业务对象 |
| 删除 | `request_delete`、`cancel_delete`、`confirm_delete` | 请求删除、取消、确认。只有独立的用户确认能完成删除 |

## 模型工具

[进程内 MCP 目录](../src/conversation_mcp.cpp)在每轮按构建、当前帧、目标、权限和执行阶段组装。模型收到的是当轮的函数名、说明和 JSON Schema。调用按工具回执继续，修复时可收窄到原范围。`capability.list`、MCP 工具列表和卡片可点击事件是三个不同的检查点。

| 提供方 | 函数 | 输入、作用和必要条件 |
| --- | --- | --- |
| `system.runtime` | `system_time` | 当前日本标准时间，不创建时钟 |
| `system.runtime` | `system_status` | 获准时读取一次 Core 存储可用性 |
| `system.runtime` | `aios_retrieve` | 检索当前获准的本地能力说明，按查询提供相关片段 |
| `system.local` | `system_clock` | 指定 `zone`、可选 `at`、夏令时歧义选择及至多 32 个 `zones`，返回当地日期、时间和月历信息 |
| `system.local` | `system_agenda` | `calendar` 查 1 至 42 天的安排，`busy` 合并事件占用，`due` 查到期，`month` 查逐日数量。支持时区、分页和有效的近期日期引用 |
| `system.local` | `system_calculate` | 一次性计算 `expression`，换算同时给 `from`、`to`。不建立可编辑的计算器对象 |
| `system.local` | `system_device` | 读取来宾 CPU、内存、存储、运行时间和负载，未采样项可缺省 |
| `system.personal` | `system_objects_list` | 按字段种类、标题子串、分页或可见目标查找，包含没有打开视图的对象。返回本轮对象引用与修订 |
| `system.personal` | `system_object_apply` | 一次申请一个管理或业务动作。改已有记录用有效 `object_ref` 和对应字段。删除只能发起申请 |
| `system.settings` | `system_settings_read` | 读 `items` 内的偏好或状态。省略时读全量。无凭据、IP、SSID 或网页内容 |
| `system.settings` | `system_settings_show` | 打开完整或按项组合的真实设置卡片，也可移动、关闭。单独一批调用，无直接写值参数 |
| `system.canvas` | `canvas_discover` | 发现原生绘制语法、控件、事件、资源限制和绑定能力 |
| `system.canvas` | `canvas_inspect` | 读取当前可用区域、目标和布局约束，可带 `plan` 试测。编辑要声明目标 |
| `system.canvas` | `canvas_apply` | 检查后按核准范围提交原生场景事务，验证实际帧和命中 |
| `system.canvas` | `canvas_dismiss` | 按本帧可关闭的 `targets` 选择性或批量移除视图，保留数据。应用外框另有动作 |
| `system.canvas` | `canvas_window` | 使用应用外框或启动器的当帧引用与已开放动作。关闭 Orbit 直接结束临时会话 |
| `system.canvas` | `canvas_layout` | 组合应用表面、内部控件和绑定。重排不重复导航 |
| `system.canvas` | `canvas_web_inspect` | WebView 可用时检查卡片定义、可编辑范围和布局，手输值不随之导出 |
| `system.canvas` | `canvas_web_apply` | WebView 可用时批量创建、改定义、重排或关闭卡片。权限、绑定、可见性、实际帧均要通过 |
| `app.orbit` | `orbit_status` | 当前浏览服务公开的状态及表面状态，不提供网页正文或历史 |
| `app.orbit` | `orbit_controls` | 查 A 的可绑定端口、B 的预绑定组件及可用布局资料，以模式和当轮描述为准 |
| `app.orbit` | `orbit_open` | WA/WB 公开浏览模式获准后打开本轮目标。改布局不产生打开授权 |

[完整的 22 份函数说明和 JSON Schema](capabilities.tools.json)由[双架构来宾实测](../tools/cross/capability_probe.py)导出。文件按函数名排序，可按 `function.name` 查找。测试用临时盘、空白 Orbit 和一张合成 WebView，合并不同阶段的函数描述，把临时窗口引用替换为 `<browser>` 和 `<web_card>`。它是开发时的参考文件，运行时仍按当轮上下文重新签发可用的引用与约束。

| 什么情况下查看 | 观察到的差异 |
| --- | --- |
| 串口 `ai share status` 授权下一题 | 开放一次 `system_status`，消费后撤下。授权时不同时开放 Orbit 内部布局和导航 |
| 新建第一张 WebView 前后 | `canvas_web_apply` 从只有创建扩展到编辑、布局和关闭，增加 `canvas_web_inspect` 和目标引用。可对比[无已开卡片时的 8 个业务与设置函数](learning/evidence/48-tools.json) |
| 原生绘制前后 | `canvas_inspect` 成功后才出现 `canvas_apply` |
| 打开网站 | 样例 `orbit_open` 是官网候选模式，需要 `site` 与 `hostname`。用户已给出确切地址时，工具只收空对象，目标由 Core 固定 |
| 用户修改授权或对象变化 | 后续调用仍核对权限和实际画面，过期引用不可直接重用 |

本地业务依赖可用对象库、完整且允许共享的画布上下文。恢复、撤权、切换模式、窗口变化都可能使旧引用过期。不能用某一次截取的工具列表代替这份并集，也不能把并集当作某一轮可用的权限。

## 本机系统应用

[业务类型表](../src/service_types.hpp)集中声明类型和动作。多个应用可以共享一个对象或同一张视图。Core 和系统服务保存事实，重画外观无需重建记录。可离线继续操作已绑定的控件。

| 应用或服务 | 字段 | 全部业务动作 | 状态归属和语义 |
| --- | --- | --- | --- |
| 备忘录 | `memo` | `memo.set`、`memo.append` | 本机替换、追加正文。用户输入自动保存 |
| 清单 | `check` | `check.set`、`check.rename` | 完成状态、标签。界面可投影已勾选数和百分比 |
| 时钟 · 倒计时 | `timer` | `timer.set`、`timer.start`、`timer.pause`、`timer.reset` | 设置 1 至 86400 秒并开始，继续、暂停、复位。关闭不中断，重启按截止时间恢复 |
| 计数器 | `counter` | `counter.increment`、`counter.decrement`、`counter.reset` | 加一、减一、还原初值 |
| 日历 | `event` | `event.update` | 标签、起止、时区、全天、提前量、重复与截止规则 |
| 提醒事项 | `reminder` | `reminder.update`、`reminder.set` | 修改规则与标记完成分开，按发生项处理重复提醒 |
| 时钟 · 闹钟 | `alarm` | `alarm.update`、`alarm.set` | 修改时间、时区和重复规则，单独启停 |
| 时钟 · 秒表 | `stopwatch` | `stopwatch.start`、`stopwatch.pause`、`stopwatch.lap`、`stopwatch.reset` | 累计计时与分圈，最多保留 32 个分圈点 |
| 通讯录 | `contact` | `contact.update` | 只改请求指定的姓名、电话、邮箱、机构、地址或生日 |
| 日记 | `journal` | `journal.set`、`journal.append` | 按日期记录，替换或追加正文 |
| 文稿 | `document` | `document.set`、`document.append` | 本机纯文稿正文，不提供任意文件访问 |
| 计算器 | `calculator` | `calculator.set`、`calculator.press` | 替换表达式或按一个键。Core 计算结果、错误和按等号后的输入状态 |
| 到期通知 | 由事件、提醒、闹钟等生成 | `notice.dismiss`、`notice.snooze` | 按原 `fire_ms` 处置一次通知，保留重复规则 |

`system_object_apply` 的另外四个管理动作是 `create` 新建、`add` 增加字段、`request_delete` 请求删除、`open` 重新打开已有视图。最后一项需要有可用视图宿主。要为已有记录新建不同外观，可用 `canvas_web_apply` 绑定当前 `object_ref`。关掉卡片、删除对象、删除预制件是独立操作。

时区默认 `Asia/Tokyo`，可选编入镜像的 IANA 时区。世界时钟、月历、忙闲、单位换算和设备监视可只读工作。`F4` 查看日历和到期记录，关机期间错过的提醒只列入到期列表。`F5` 在本地资料中检索并打开对象。对象标题搜索和本地正文搜索的共享范围不同。详细的时间规则、参数和可见字段见[本机系统服务](local-services.md)。

### 模型怎样指定业务数据

`system_object_apply` 创建对象时用 `action`、`title` 和 `data`。每个字段都有该对象内唯一的 `id`、`kind` 和 `value`。也可以用 `field`、`kind`、`value` 给一个新字段。`add` 针对已有 `object_ref`。编辑时用 `action`、本轮 `object_ref`、已有 `field` 和该动作需要的 `value`，不能用类型名猜字段 ID。`open` 和 `request_delete` 只需动作与对象引用。标题最长 96 个 UTF-8 字节。单个对象最多 64 个字段，其中备忘录最多 4 个。

| 字段 | 创建时的 `value` | 编辑参数 |
| --- | --- | --- |
| `memo`、`document` | 正文字符串，最多 4096 个 UTF-8 字节 | 替换和追加均给文本 |
| `check` | 一行标签，最多 512 个 UTF-8 字节，独立 `checked` 可选 | 传布尔值勾选，改名传单行文字 |
| `timer`、`counter` | 秒数、初值分别为 1 至 86400、−999999 至 999999 的整数 | 设定时长给整数秒。启停、复位和加减一无值 |
| `event` | `start`、`end`，可选 `all_day`、`lead_minutes`。结束时间不含在内，提前量 −1 关闭提醒 | 用 `event.update` 只传改动的属性 |
| `reminder`、`alarm` | 前者可有 `at`、`done`，后者需要 `at`，`enabled` 可选 | `update` 传局部属性。`set` 给布尔值，重复提醒按最早未完成项完成或撤回上次完成 |
| `stopwatch` | 是否开始计时的布尔值 | 启停、分圈和复位无值 |
| `contact` | `name`、`phone`、`email`、`organization`、`address`、`birthday` 的受检组合 | 局部修改。邮箱等用户输入经当轮受控文本引用处理 |
| `journal` | `date` 和 `body` | 传需要替换或追加的正文，保留日期 |
| `calculator` | 字符串，空串或最多 256 字节的表达式 | `calculator.set` 给表达式，`calculator.press` 给单个规范键字符串。如 `"7"`，不能交付任意脚本 |
| 通知 | 服务按发生时刻产生 | 处置通知传对应的 `fire_ms`，稍后提醒为 9 分钟，保留提醒本身的完成状态 |

事件、提醒和闹钟共用 `label`、`zone`、`fold`、`repeat` 和 `until`。本地时间如 `2030-01-16T10:00`，全天日期如 `2030-01-16`。重复截止日包含当天。夏令时重叠通过 `earlier` 或 `later` 指定。只有日期的提醒不主动打扰。单次、每日、工作日、每周、每月和每年的实际枚举见下方索引。

### 查询和读数

- `system_calculate` 使用 `+`、`-`、`*`、`/`、`^`、括号和后缀 `%`。常数与内置函数见索引，`ln` 是自然对数，`log` 以 10 为底，三角函数使用弧度。单位只能同量纲转换。按键白名单与表达式函数表分别核对。
- `system_device` 提供操作系统、内核、架构、在线 CPU 数、运行秒数、内存、三个负载平均值等。`cpu_percent` 和 `sample_ms` 需要有效采样，存储容量和可用内存按可用性返回。WebView 可绑定的 9 个显示属性使用单独的 `device.*` 名称，容量为 MiB。不会导出进程清单。

## 设置

`F6` 或顶栏“设置”打开完整面板。模型用同一张原生卡片选择一项或多项，不能替用户拨动开关。用户在开关上按下并释放后，受信 UI 把键、值、期望修订交给 Core。写入成功后再更新显示，设置保存在本机对象盘中。WebView 拿不到写设置的授权。

| 设置键 | 用户界面 | 实际影响 |
| --- | --- | --- |
| `dark_mode` | 深色模式开关 | 白板、系统浮层、适配的原生控件和使用主题变量的卡片。固定配色、网页与媒体保留原色 |
| `show_grid` | 显示网格点开关 | 只改变网格点显示，保持原有 VU 坐标和拖拽吸附 |
| `reduce_motion` | 减弱动态效果开关 | 减少系统的白板出现与消失过渡，保留内容刷新和计时 |
| `wifi` | 无线设备是否存在，只读 | 探测来宾无线网卡。未检测到时显示“未检测到无线网卡”，不模拟开关或可用网络 |
| `network` | 网络连接，只读 | 以来宾接口、链路和可用地址判断，不能据此断言外网或具体服务可达 |

| 用户目标 | 函数与参数示例 |
| --- | --- |
| 打开常规设置 | `system_settings_show` · `{}` |
| 打开深色模式 | `system_settings_show` · `{"items":["dark_mode"]}`，提供一行开关，等待用户选择 |
| 打开 Wi-Fi | `system_settings_show` · `{"items":["wifi"]}`，自动补充 `network` |
| 只看两项 | `system_settings_show` · `{"items":["show_grid","reduce_motion"]}` |
| 查看当前设置状态 | `system_settings_read` · `{"items":["dark_mode","network"]}` |
| 移动、收起 | `system_settings_show` · `{"action":"move","at":[24,12]}` 或 `{"action":"close"}` |

[设置目录](../src/system_settings.hpp)决定哪些项可改，[MCP 说明](../src/settings_tools.hpp)从同一目录生成可选项。[受信控件](../src/settings_paint.hpp)在本地绘制和命中。虚拟机中没有无线设备时，网络页仍能查看实际以太网连接。

## 交互卡片

一张 WebView 卡片可自行选择矩形大小、响应式 HTML、CSS 和受限 SVG。内容从顶部开始，四角按实际外框裁剪并命中。右上角为悬浮系统按钮，顶部中间留有拖动位置。排版时按当前白板返回的 `controls_overlay_vu` 避让按钮。外框不再扣标题栏高度。

- 基础绑定涵盖时钟、日期、计时进度、计数、清单统计、备忘录和清单输入。`timer.toggle` 在本地按实际状态映射开始或暂停，`progress.save` 属于进度保存。它们不是独立的对象写入动作。
- 结构化记录有 41 个读属性和 13 个可编辑属性。`event.label`、`reminder.label`、`alarm.label`、`contact.name` 等编辑事件按字段转换为受检的业务更新。机器索引列出全部对应关系。只读标签不会因此得到写权限。
- WebView 内只允许[受检标记](../orbit/widget-markup.hpp)、[SDK](../orbit/widget-sdk.hpp)和[已编译绑定](../src/service_bindings.hpp)。不接收模型脚本。校验同时覆盖事件、目标、键值和实际用户输入。重排和恢复不触发业务。
- [卡片主题](html-cards.md)使用 `var(--aios-bg)`、`var(--aios-fg)`、`var(--aios-panel)`、`var(--aios-muted)`、`var(--aios-line)`、`var(--aios-accent)`。自定颜色直接写 CSS，切主题不会强制反色。

例如一个字段 ID 为 `q`、种类为 `calculator` 的对象可以这样绑定。按键的文字、大小、网格和位置由 AI 设计，`data-key` 的业务含义由 Core 决定。只提供合法键值，且同卡必须能看到相同字段的表达式或结果。

```html
<output data-bind="calculator.expression" data-target="q"></output>
<output data-bind="calculator.result" data-target="q"></output>
<button data-action="calculator.press" data-target="q" data-key="7">7</button>
<button data-action="calculator.press" data-target="q" data-key="*">×</button>
<button data-action="calculator.press" data-target="q" data-key="6">6</button>
<button data-action="calculator.press" data-target="q" data-key="=">=</button>
```

这是绑定片段，创建对象还要提供 `data` 或授权的对象引用。模型无需逐键参与。按键、别名、可换算单位和可用标签详见索引。[计算与按键实现](../src/calculator.hpp)与[来宾验证](learning/48-settings-keypad.md)可用于排查。

## 画布和浏览器

| 层 | 最小可组合单位 | 谁负责什么 |
| --- | --- | --- |
| Canvas 0.2 | `point`、`line`、`circle`、`rect`、`text` | 原生场景在 `graphic` 内按图元绘制。容器、文本、按钮、开关、滑杆和预制件是更高层节点 |
| 场景事务 | `create`、`patch`、`move`、`remove`、`bind`、`unbind` | 创建、修改、移动、移除、绑定和解绑。自动布局与用户指定操作分别校验 |
| WebView | `create`、`patch`、`layout`、`close` | 由一张卡片承载受限的 HTML、CSS、SVG 和事件绑定。独立渲染，不把整个页面当原生图元 |
| Canvas 0.3 | `surface`、`panel`、`text_input`、`button`、`prefab` 等 | 通用布局节点、控件和条件显隐。确切种类依当前接入模式和端口授权 |
| Orbit 窗口 | `move`、`resize`、`maximize`、`restore`、`minimize`、`close` | 当前视图按状态提供动作子集。开机在工作区左上角显示空地址框。`restore` 可展开地址框。最小化保留会话，关闭销毁临时会话并在原位保留空地址框 |
| Orbit 业务 | `tabA.page`、`tabA.address`、`tabA.back`、`tabA.forward`、`tabA.reload`、`tabA.stop`、`tabA.go` | 单标签内容表面、地址编辑和导航。`tabA.home` 与 `tabA.start` 为内部端口 |

在启用程序坞的白板上，[上下文与画布检查](../src/conversation_context.cpp)的 `floating_controls_vu` 给出四格和输入球各自常驻的 `[x,y,w,h]`。自动摆放会避开这两处，请勿把关键按钮放在下面。窗口仍可铺到底边，程序坞展开不改变工作区高度。

[Orbit 的公开端口与预制件](../orbit/controls.cpp)由同一个浏览服务提供。A/WA 允许 AI 自由组合，B/WB 允许使用预绑定组件，C/W 由应用管理内部界面。`daily`、`compact`、`reading` 是可选的日常、紧凑、阅读布局。新建、改变外观和恢复布局均不应自行导航。外框操作不授权读取网页、历史、账号信息或任意模拟输入。更多见[原生 Canvas](learning/35-native-canvas.md)和[窗口操作](learning/39-window-actions.md)。

## 程序坞和原生 Linux 窗口

| 兼容入口 ID | 固定 Linux 可执行文件 | 来宾 UID | 所有者与使用范围 |
| --- | --- | --- | --- |
| `wechat` | `/usr/bin/wechat` | `1010` | [微信 Linux 版](linux-apps.md)。官方应用拥有登录、业务、界面和私有文件。仅在独立 Linux 镜像中可启动。联网版为微信提供专用网卡和独立 HOME，离线版使用临时 HOME |
| `gtk` | `/usr/bin/gtk3-widget-factory` | `1011` | GTK 3 示例。使用相同的标准 Wayland 路径验证独立窗口、菜单和键盘操作 |

- **本地入口。** [底部程序坞](dock.md)在基础版与 Orbit 的白板上可用。四格或 F7 展开，方向键选项，Enter 激活，右键或 Shift+F10 管理固定顺序，Esc 返回。Orbit 的 `orbit` 项由内置浏览器提供。窗口总览直接列出内容卡片。设置、提醒、资料库复用现有服务。
- **授权与目标。** 表中两个受信入口来自[镜像安装目录](../src/linux_catalog.h)。只接受本地输入选择，启动参数固定。系统通过内置通道传递应用编号、当前窗口引用、区域和输入。Linux 应用不需要 AIOS SDK。模型目录没有任意启动命令，也没有微信业务、截图、读取输入或代发消息的能力。
- **窗口管理。** L6 对已写帧的窗口执行聚焦、拖动、最小化、恢复和请求关闭。有尺寸协商能力的窗口还可缩放和最大化。按窗口代次处理操作，菜单归属其父窗口。关闭结果以应用撤下窗口为准，退出另看进程。输入焦点、像素、标题和账号数据不会写入程序坞配置。
- **验证。** Windows 用 `AIOS.cmd test-dock all` 验证程序坞，用 `AIOS.cmd linux-build all` 和 `AIOS.cmd linux-test all` 构建并验证独立实验盘。运行 `AIOS.cmd test-drag all` 检查高频拖动，`AIOS.cmd linux-test-online all` 验证微信联网、Orbit HTTPS、合成凭据握手与独立盘冷启动。见[离线记录](learning/50-linux-apps.md)及[联网记录](learning/51-linux-online.md)。两种入口的网络与挂载由启动器选择，Core 和 MCP 没有新增微信业务权限。新增 Linux 入口时同时更新本表、受信安装目录、只读卷、运行身份、程序坞和对应的临时来宾测试。

## 更新流程

1. 新建应用或改动现有能力时，检查 [Core](../src/core.cpp)、[MCP](../src/conversation_mcp.cpp)、[业务](../src/service_types.hpp)、[绑定](../src/service_bindings.hpp)、[WebView](../orbit/widget-markup.hpp)和应用目录。写明作用、拥有者、参数、受限条件、关闭与删除的区别以及验证入口。
2. 如果新增注册方式，先在[索引脚本](../tools/check-capabilities.py)中补充提取和一致性检查。先更新本页正文，再执行 `python3 -B tools/check-capabilities.py --write`。Windows 可用 `.\.cache\win\python\python.exe -B -X utf8 tools\check-capabilities.py --write`。
3. 执行 `python3 -B tools/check-capabilities.py --check`，审阅生成的差异。`--json` 可导出机器可读并集。检查会比对 Core 权限列、提供方和函数清单、业务字段和动作、设置表以及机器索引。运行时鉴权、撤权、正反例、重启和来宾像素仍需单独验证。
4. 涉及模型工具声明时，在更新源码和正文并构建两种 Orbit 镜像后，用 `.\.cache\win\python\python.exe -B -X utf8 tools\cross\capability_probe.py all --export` 导出两份临时机样例。检查两个架构一致，核对 `build/capabilities-x86_64.json` 的参数和占位符，再同步到 `docs/capabilities.tools.json`。新工具有特定的开放条件时，同时补充相应的来宾测试场景。
5. 合入同一项修改。Windows 原生构建和 `make test-host` 都会检查本页。用 `.\AIOS.cmd test-capabilities` 或 `make test-capability-guide` 额外运行清单回归。按影响运行 `.\AIOS.cmd test-mcp all`、`.\AIOS.cmd test-services all --mode all` 等来宾回归。未实现的服务只写入规划。

## 机器索引

下表由源码提取。每一行单独计数，交叉项按不同调用层分别列出。勿手改标记之间的内容。

<!-- capability-index -->

| 来源或能力组 | 数量 | 当前声明 |
| --- | ---: | --- |
| Core IPC | 20 | `system.objects @ guest_runtime` `system.settings @ guest_runtime` `system.desktop @ guest_runtime` `widget.progress @ guest_runtime` `web.access @ guest_runtime` `system.status @ user` `capability.list @ user` `event.subscribe @ user` `event.unsubscribe @ user` `object.put @ user` `object.get @ user` `object.list @ user` `admin.stats @ admin` `system.reboot @ guest` `system.poweroff @ guest` `clock.alarm.get @ runtime` `clock.alarm.set @ runtime` `session.check_shell @ guest_runtime` `canvas.prefab.save @ guest_runtime` `canvas.prefab.load @ guest_runtime` |
| 设置可切换项 | 3 | `dark_mode` `show_grid` `reduce_motion` |
| 设置只读项 | 2 | `wifi` `network` |
| system.desktop 操作 | 2 | `read` `write` |
| system.desktop 分区 | 3 | `dock` `native` `web` |
| Linux 兼容入口 | 2 | `wechat @ /usr/bin/wechat @ 1010` `gtk @ /usr/bin/gtk3-widget-factory @ 1011` |
| system.settings 操作 | 2 | `get` `set` |
| system.objects 操作 | 27 | `action` `add` `agenda` `begin` `calculate` `cancel_delete` `clock` `close` `confirm_delete` `create` `device` `discard` `finish` `geometry` `hide` `inbox` `inspect` `list` `load` `notifications` `read` `recent` `request_delete` `resume` `search` `stage` `summary` |
| widget.progress 操作 | 5 | `bind` `list` `load` `revoke` `save` |
| web.access 操作 | 11 | `back` `bind` `discover` `forward` `navigate` `open` `relayout` `reload` `reserve` `revoke` `stop` |
| MCP 提供方 | 6 | `app.orbit` `system.canvas` `system.local` `system.personal` `system.runtime` `system.settings` |
| MCP 函数 | 22 | `aios_retrieve` `canvas_apply` `canvas_discover` `canvas_dismiss` `canvas_inspect` `canvas_layout` `canvas_web_apply` `canvas_web_inspect` `canvas_window` `orbit_controls` `orbit_open` `orbit_status` `system_agenda` `system_calculate` `system_clock` `system_device` `system_object_apply` `system_objects_list` `system_settings_read` `system_settings_show` `system_status` `system_time` |
| 业务字段类型 | 12 | `memo` `check` `timer` `counter` `event` `reminder` `alarm` `stopwatch` `contact` `journal` `document` `calculator` |
| 字段与通知动作 | 29 | `memo.set` `memo.append` `check.set` `check.rename` `timer.set` `timer.start` `timer.pause` `timer.reset` `counter.increment` `counter.decrement` `counter.reset` `event.update` `reminder.update` `reminder.set` `alarm.update` `alarm.set` `stopwatch.start` `stopwatch.pause` `stopwatch.reset` `stopwatch.lap` `contact.update` `journal.set` `journal.append` `document.set` `document.append` `calculator.set` `calculator.press` `notice.dismiss` `notice.snooze` |
| 对象管理动作 | 4 | `create` `add` `request_delete` `open` |
| 按键值 | 31 | `0` `1` `2` `3` `4` `5` `6` `7` `8` `9` `.` `+` `-` `*` `/` `^` `%` `(` `)` `=` `clear` `backspace` `sign` `sqrt` `square` `pi` `sin` `cos` `tan` `ln` `log` |
| 计算常数与函数 | 13 | `pi` `e` `sin` `cos` `tan` `sqrt` `abs` `ln` `log` `exp` `floor` `ceil` `round` |
| 日程重复规则 | 6 | `once` `daily` `weekdays` `weekly` `monthly` `yearly` |
| 设备查询字段 | 15 | `os` `kernel` `architecture` `cpus` `uptime_seconds` `ram_bytes` `free_bytes` `load_1m` `load_5m` `load_15m` `available_bytes` `data_bytes` `data_available_bytes` `cpu_percent` `sample_ms` |
| 按键别名 | 10 | `× → *` `÷ → /` `− → -` `± → sign` `AC → clear` `C → clear` `⌫ → backspace` `√ → sqrt` `x² → square` `π → pi` |
| 换算 · length | 8 | `mm` `cm` `m` `km` `in` `ft` `yd` `mi` |
| 换算 · area | 7 | `mm2` `cm2` `m2` `ha` `km2` `ft2` `acre` |
| 换算 · mass | 6 | `mg` `g` `kg` `t` `oz` `lb` |
| 换算 · volume | 7 | `mL` `L` `m3` `gal_us` `cup_us` `tsp_us` `tbsp_us` |
| 换算 · time | 5 | `ms` `s` `min` `h` `day` |
| 换算 · temperature | 3 | `C` `F` `K` |
| 换算 · speed | 4 | `m/s` `km/h` `mph` `kn` |
| 换算 · data | 9 | `B` `kB` `MB` `GB` `TB` `KiB` `MiB` `GiB` `TiB` |
| 换算 · energy | 5 | `J` `kJ` `kcal` `Wh` `kWh` |
| 换算 · pressure | 4 | `Pa` `kPa` `bar` `atm` |
| 换算 · angle | 2 | `rad` `deg` |
| 记录属性 | 41 | `event.label` `event.start` `event.end` `event.zone` `event.repeat` `event.all_day` `event.lead_minutes` `event.until` `reminder.label` `reminder.at` `reminder.zone` `reminder.done` `reminder.overdue` `reminder.repeat` `reminder.until` `reminder.all_day` `reminder.completed_through` `alarm.label` `alarm.at` `alarm.zone` `alarm.repeat` `alarm.enabled` `alarm.until` `stopwatch.elapsed_ms` `stopwatch.running` `stopwatch.state` `stopwatch.lap_count` `stopwatch.laps_ms` `stopwatch.lap_durations_ms` `contact.name` `contact.phone` `contact.email` `contact.organization` `contact.address` `contact.birthday` `journal.date` `journal.body` `document.body` `calculator.expression` `calculator.result` `calculator.error` |
| 可编辑属性 → 卡片事件 | 13 | `event.label → event.label` `reminder.label → reminder.label` `reminder.done → reminder.set` `alarm.label → alarm.label` `alarm.enabled → alarm.set` `contact.name → contact.name` `contact.phone → contact.phone` `contact.email → contact.email` `contact.organization → contact.organization` `contact.address → contact.address` `journal.body → journal.set` `document.body → document.set` `calculator.expression → calculator.set` |
| 设备属性 | 9 | `device.architecture` `device.cpus` `device.cpu_percent` `device.ram_mib` `device.available_mib` `device.data_mib` `device.data_free_mib` `device.uptime` `device.load_1m` |
| 按钮动作 | 11 | `calculator.press` `timer.toggle` `timer.reset` `counter.increment` `counter.decrement` `counter.reset` `progress.save` `stopwatch.start` `stopwatch.pause` `stopwatch.lap` `stopwatch.reset` |
| 基础读绑定 | 9 | `clock` `time.now` `date` `timer.remaining` `counter.value` `timer.progress` `checks.done` `checks.total` `checks.percent` |
| 基础输入绑定 | 2 | `check.label` `memo.body` |
| 基础输入事件 | 3 | `check.rename` `check.set` `memo.set` |
| 设置视图动作 | 3 | `show` `close` `move` |
| 日程查询模式 | 4 | `calendar` `due` `busy` `month` |
| HTML 元素 | 68 | `div` `span` `section` `article` `aside` `header` `footer` `main` `nav` `h1` `h2` `h3` `h4` `h5` `h6` `p` `hr` `br` `wbr` `b` `strong` `i` `em` `u` `s` `small` `mark` `sub` `sup` `abbr` `bdi` `time` `code` `kbd` `samp` `pre` `blockquote` `q` `cite` `del` `ins` `figure` `figcaption` `ol` `ul` `li` `dl` `dt` `dd` `table` `caption` `colgroup` `col` `thead` `tbody` `tfoot` `tr` `th` `td` `label` `input` `textarea` `button` `output` `progress` `meter` `details` `summary` |
| SVG 元素 | 18 | `svg` `g` `defs` `path` `rect` `circle` `ellipse` `line` `polyline` `polygon` `text` `tspan` `title` `desc` `linearGradient` `radialGradient` `stop` `clipPath` |
| 绑定属性 | 11 | `data-action` `data-key` `data-bind` `data-target` `data-offset` `data-seconds` `data-value` `data-zone` `data-format` `data-true` `data-false` |
| 主题变量 | 6 | `--aios-bg` `--aios-fg` `--aios-muted` `--aios-panel` `--aios-accent` `--aios-line` |
| WebView 操作 | 4 | `create` `patch` `layout` `close` |
| 兼容元素 | 13 | `heading` `text` `badge` `divider` `row` `column` `check` `input` `clock` `countdown` `counter` `meter` `button` |
| 兼容按钮绑定 | 6 | `progress.save` `timer.toggle` `timer.reset` `counter.increment` `counter.decrement` `counter.reset` |
| Canvas 0.2 场景操作 | 6 | `create` `patch` `move` `remove` `bind` `unbind` |
| Canvas 0.2 节点 | 13 | `column` `row` `window` `group` `text` `title` `label` `rule` `graphic` `button` `switch` `slider` `prefab` |
| 原生图元 | 5 | `point` `circle` `line` `rect` `text` |
| 原生事件 | 3 | `button → activate` `switch → changeRequested` `slider → commitRequested` |
| 事件映射 | 5 | `false` `reset` `toggle` `true` `value` |
| 原生时间源 | 4 | `timeA.hour` `timeA.minute` `timeA.second` `timeA.hms` |
| 图元颜色 | 11 | `ink` `muted` `paper` `accent` `red` `green` `blue` `orange` `white` `black` `none` |
| 布局节点 | 9 | `surface` `text_input` `button` `panel` `prefab` `group` `text` `line` `ellipse` |
| 布局 · tones | 6 | `neutral` `blue` `teal` `amber` `rose` `ink` |
| 布局 · shapes | 3 | `soft` `round` `square` |
| 布局 · variants | 2 | `filled` `outline` |
| 布局 · displays | 2 | `icon` `label` |
| 窗口动作 | 6 | `close` `maximize` `minimize` `move` `resize` `restore` |
| Orbit 公开端口 | 7 | `tabA.page` `tabA.address` `tabA.back` `tabA.forward` `tabA.reload` `tabA.stop` `tabA.go` |
| Orbit 内部端口 | 2 | `tabA.home` `tabA.start` |
| Orbit 显隐条件 | 4 | `busy` `idle` `canBack` `canForward` |
| Orbit 预制件 | 4 | `app/orbit/NavigationBar@1.0.0` `app/orbit/Page@1.0.0` `app/orbit/AddressField@1.0.0` `app/orbit/NavigationBar@2.0.0` |
| Orbit 整体布局 | 3 | `daily` `compact` `reading` |

<!-- /capability-index -->
