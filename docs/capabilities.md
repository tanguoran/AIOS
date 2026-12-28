# AIOS 系统应用与 Core 能力全集

这份清单按实现列出 v0.0.7 开发线的全部注册项，包含基础版与 Orbit、不同接入模式和运行状态的并集。新增 App、能力、字段、端口或权限时，代码和本文必须在同一次变更中更新。

**文件服务与文件夹卡片。** [底层操作](#本机文件服务)经 `system.files` 接入。[我的文件](#文件夹卡片)使用本机原生控件。项目 AI 检索和 Linux 应用共享仍按[设计提案](filesystem.md)推进。[九个 MCP 工具草案](../prototype/files/tools.json)只用于独立实验，不计入运行时参数全集。

| 要查什么 | 入口 | 数量如何理解 |
| --- | --- | --- |
| 哪些操作跨进程进入 Core | [Core 注册表](#core-注册表) | 21 个 IPC 入口，部分只在相应构建中存在 |
| 哪里可以操作文件 | [本机文件服务](#本机文件服务) | 24 个本机操作，其中变更计划支持 11 种动作 |
| 模型能申请什么 | [模型工具](#模型工具) | 8 个进程内 MCP 提供方，合计 25 个函数 |
| 日历、计算器等能做什么 | [本机系统应用](#本机系统应用) | 12 类持久字段，29 个字段与通知动作，另有 4 个对象管理动作 |
| 点一下会改动什么 | [设置](#设置)、[交互卡片](#交互卡片) | 3 个用户开关、2 个状态项，另有本机专用的密钥输入面板。卡片的字段、事件和键值单独绑定 |
| AI 能画到多细 | [画布和浏览器](#画布和浏览器) | 分清原生场景、WebView 表达、App 布局和浏览业务 |
| 程序坞怎样启动桌面软件 | [程序坞和原生 Linux 窗口](#程序坞和原生-linux-窗口) | `linux_app` 打开或关闭微信、GTK 示例、终端和已安装应用。`dock_card` 编排真实入口。[终端外观](#文件打开安装和终端)可单独调整 |
| 键盘、输入法和复制粘贴 | [系统输入](#系统输入) | 白板内的本地交互。输入球、资料库、Orbit、卡片和原生应用共享，不增加模型工具 |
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
| `system.settings` | guest_runtime | `get` 读偏好与当前设备状态，`set` 按所有者和预期修订改一个开关。受信 UI 提交。独立的 `downloads_get` 和 `downloads_set` 管理 Orbit 保存位置询问偏好 |
| `system.files` | guest_runtime | 基础版和 Orbit 共用的[本机文件服务](#本机文件服务)。仅当前受信运行时可向独立文件进程请求目录、版本、读写流、变更和回收。需要已配对的专用文件卷 |
| `system.desktop` | guest_runtime | 基础版和 Orbit 版。按 UID 读写本机内容卡片快照和程序坞偏好。仅受信 Canvas 运行时调用，不对模型、Shell 或 WebView 开放 |
| `widget.progress` | guest_runtime | Web 卡片构建。`bind`、`list`、`load`、`save`、`revoke` 管理旧版进度绑定和存取 |
| `web.access` | guest_runtime | Orbit 构建。`discover`、`bind`、`relayout`、`reserve`、`revoke` 管理浏览权限。`open`、`navigate`、`back`、`forward`、`reload`、`stop` 依会话和动作授权执行 |

### system.desktop 的所有子操作

`read` 按分区和字节偏移读取，`write` 传分区、偏移、总字节数和本片内容。Core 从来宾进程身份确定用户，校验整个记录后才替换。设置面板、网页会话、模型历史和授权均不进入桌面记录。用[独立临时对象盘](learning/49-desktop-restore.md)关机再启动，核对可见卡片、已关闭项和业务修订。

| 本机分区 | 传输约束 | 谁提供数据，重启时恢复什么 |
| --- | --- | --- |
| `native` | 每片最多 40 KiB，整份最多 4 MiB | 原生 Canvas 的声明和局部交互状态 |
| `web` | 每片最多 40 KiB，整份最多 4 MiB | WebView 的纯展示定义、层次、位置和已有对象的本机引用。业务值重新从 `system.objects` 读取 |
| `dock` | 偏移 0，最多 512 字节 | 程序坞的 `dock_preferences` 表。版本 1 的 `items` 恰好一项，`pins` 是有序、不重复的已知入口 ID，`auto` 指示离开后是否收起。拒绝未知 ID、额外字段和程序路径。偏好不启动应用 |
| `folders` | 偏移 0，最多 32 KiB 与 8 张卡片 | [文件夹卡片](#文件夹卡片)的 `folder_views` 和 `folder_queries` 按用户一起提交。用卷根、目录和锚点重新查 `system.files`。不保存目录结果或未提交输入 |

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

## 本机文件服务

`system.files` 只向真实来宾 UID 1000 的受信图形运行时开放。Core 核验对端后通过专用通道委托 `aios-files`，后者以 UID 1005 独占私有版本库和 SQLite。基础版、Orbit 和 Linux 兼容镜像都使用同一服务。无配对卷时返回离线状态。Shell 的 `files status` 只能经图形运行时查询卷状态、格式版本和可用空间。文件 IPC 不对网页、普通应用或模型开放。

**[用户主目录](learning/57-terminal-home.md)。** 有可写配对文件卷和 Linux 运行环境时，「我的文件」的根与终端原有的 `cd ~` 同指 `/home/app`。WA、Linux 联网版和离线 Linux 各用本入口的卷。首次打开此卷时合并旧目录，保留原文件名和同名文件的两份内容。文件服务继续持有引用、标签、历史及操作回执。私有子进程 `aios-home` 只以终端 UID 1012 操作主目录和卷上暂存区。它不注册新端口、模型工具或任意路径能力。应用安装区、微信和其他 App 的 HOME 不在根内。普通无 Linux 的独立文件卷保持原文件服务。

| 本地操作 | 参数、授权与结果 |
| --- | --- |
| `volume.status`、`root.get` | 无参数，读取本机状态或“我的文件”的稳定引用与变更序号。状态字段 `home` 表明当前卷是否已连接终端主目录 |
| `folder.resolve`、`folder.ancestors`、`node.stat` | 从 `folder_ref` 按 `segments` 定位目录，或按 `node_ref` 读取父链或属性。排除已回收子树 |
| `folder.list`、`query.search` | 指定 `folder_ref`。搜索另给 `scope` 和非空 `filter`。`filter.include_hidden` 为可选布尔值，传 `false` 在分页前排除点开头的项和递归搜索中的隐藏子树，省略保留完整枚举。本层或子树的元数据，按名称、类型、时间或大小排序。可用 `cursor` 分页，结果的 `previous_cursor` 用于上一页，`offset` 是首项在当前查询中的序号，从 0 起算。另可用 `anchor_ref` 定位含某节点的页，与游标互斥。只在原范围和条件内定位 |
| `version.list`、`trash.list` | 按 `node_ref` 查文件版本或直接列出回收项。列表每页最多 50 项，变更后旧游标作废 |
| `read.block`、`write.block` | Linux 来宾的大文件通道。沿用读写流的 `stream_ref`、`offset`、`length` 和逐块校验，单次不超过 `max_block`（1 MiB）。通过已认证的 Core 连接附带一个固定大小的匿名内存文件，禁止路径、套接字和普通文件。读目标长度等于快照大小，写来源必须封存且长度等于当次请求，写偏移严格连续。所有权和提交、终止、过期与普通流相同。Orbit 保存下载与安装包读取使用该通道 |
| `read.open`、`read.range`、`read.close` | 指定文件和可选 `version_ref`，绑定已有版本或打开终端原生文件。终端原生文件按打开的描述符校验，读中变化会返回 `stale_content`。用 `stream_ref` 加 `offset` 和 `length` 每次读取最多 16 KiB 并校验，最后释放 |
| `write.begin`、`write.chunk`、`write.commit`、`write.abort` | 给出 `bytes` 和创建位置或文件及 `base_rev`。按偏移写入 `hex` 字节，提交新版本或丢弃暂存。新建时可传 `on_conflict="keep_both"`，提交事务内依次加 ` (1)`、` (2)`，以回执 `items[0].name` 为准。省略时仍拒绝同名，更新版本不接受此选项 |
| `change.plan`、`change.apply` | 按 `actions` 预检 1 至 32 个动作，持 `plan_ref` 一次提交。目录变化后重新预检。涉及删除、恢复旧版时须由受信本机界面取得单次确认 |
| `trash.purge` | 只按回收项 `node_ref` 和 `node_rev` 创建永久删除计划，单独确认后再提交。对已接入终端的目录，计划和提交时都检查是否有权清理子项。无权限则返回 `denied`，回收项保留并可还原。普通文件变更不接受直接清空 |
| `operation.status`、`operation.cancel` | 根据 `operation_ref` 查询已提交结果或取消未提交计划及写入流。未知结果不重放 |
| `changes.resume` | 传 `since` 核对序号，变化时重查可见页。不给其他进程广播私人名称 |

### 文件变更动作

| 可组合动作 | 参数和约束 |
| --- | --- |
| `mkdir`、`create_text` | `parent_ref` 和 `name`。目录可带本批 `as` 别名。文本另传 `text`，最多 8192 字节 |
| `save_text`、`restore_version` | `node_ref`、`base_rev` 及 `text` 或 `version_ref`。均生成新内容版本。已有非文本或超过 8 KiB 的文件只接受完整写入流。恢复历史须确认 |
| `rename`、`move`、`copy` | 源节点和新名称或目标父目录。移动保持身份，复制只取单文件当前版本。禁止同名覆盖和目录环 |
| `tag`、`favorite` | 节点加 `tag` 与布尔 `present`，或布尔 `enabled`，不改文件字节 |
| `trash`、`restore` | 节点和可选恢复位置、新名称。移动到废纸篓需确认，保留文件身份与历史 |

用 `.\AIOS.cmd test-home all` 检查旧卷合并、隐藏项、真实 Bash 与多卡片同步、重启和预览。另用 `--profiles` 在无密钥、临时盘的 WA 和 Linux 联网配置中核对终端创建文件、卡片刷新与预览。文件服务验证用 `.\AIOS.cmd test-files all`，可另加 `--orbit` 或 `--linux`。用 `--expiry-only` 验证实际超时，`--transfer-only` 验证分块写入、复制、原件回收及冷启动读回。用户数据卷一律为临时新盘，确认动作由临时客户端模拟，正式确认界面待接入。详见[运行契约](file-service.md)。

### Orbit 下载

- **入口与模式。** 点 Orbit 窗口的下载箭头或在 Orbit 内按 Ctrl+J。W、WA、WB 和 Linux 联网版沿用公开 HTTPS 策略。A、B、C 与 Linux 离线版只允许受控测试站。保存需要与当前配置配对的可写文件卷。
- **用户操作。** 手动提交下载地址或点击下载链接默认保存到「我的文件 / 下载」。Shift+单击可单次另存为。「每次下载前询问保存位置」打开后可逐层选目录和改文件名。目标目录不存在时也询问。「新建文件夹 → 创建」单独提交 `mkdir(parent_ref,name)` 并进入新目录，取消下载会保留已创建的目录。定位使用保存回执中的文件引用。进度、取消和最近 24 项记录仅在本次开机有效。
- **数据所有者。** `system.settings` 的 `{"op":"downloads_get"}` 返回 `ask`、`rev`，首次为 false、0。`{"op":"downloads_set","ask":true,"rev":0}` 按当前用户和预期修订写入对象盘，仅存开关。基础镜像有同一存储契约，下载界面只在 Orbit 镜像使用。
- **权限。** Web Runtime 只向受信桌面投递下载建议与隔离的临时字节。目录解析、选择、写入和提交核对均由受信桌面经 `system.files` 完成。网页没有目标路径、文件查询或上传权限。模型发起的导航没有下载权限。下载信息不进入 MCP、白板摘要或桌面恢复。
- **进程接口。** [下载通道](../orbit/download_wire.hpp)使用来宾内 `/run/orbit/download.sock`。双方核验进程身份。每个连接只表示一次任务。浏览服务提供建议名、主机、是否另存、大小及进度，桌面允许继续或关闭连接。完成时传递已解除目录链接的只读文件描述符。桌面经 `folder.resolve/ancestors/list` 选址，`write.begin(on_conflict="keep_both")`、`write.chunk`、`write.commit` 保存。放弃时 `write.abort`，结果未知时查 `operation.status`。不提供脚本、模型端口或页面回读。
- **验证。** [下载验收](learning/54-orbit-downloads.md)的 `.\AIOS.cmd test-downloads all` 在断网临时盘中通过 WPE 保存，关机后读回。加 `--linux` 验证兼容镜像。另加 `--web` 才会用无密钥的 WA 临时机访问公开 HTTPS，随后离线比对全部字节。

| Orbit 私有下载事件 | 方向均为 Web Runtime 到本机桌面 |
| --- | --- |
| `Offer` | 提议一次下载，携带建议名、主机、是否单次另存和已知字节数。桌面只可回复 `Y` 或断开 |
| `Progress` | 已经接收的累计字节数，只允许递增或相等 |
| `Complete` | 最终长度及一个只读、无目录链接的普通文件描述符。只有这一项接收描述符，之后还需核对文件服务提交 |
| `Failed`、`Full`、`Invalid` | 传输失败、空间不足或文件不完整。清理暂存，保留已有文件 |

### 文件夹卡片

- **入口和所有者。** 基础白板、Orbit 和 Linux 兼容镜像中，F5 → 我的文件或程序坞应用菜单打开当前用户根。最多 8 张。L6 用已显示帧的本机输入操作，文件服务管理目录及内容引用，Core 的 `system.desktop` 持有私有显示记录。无需联网、WebKit 或模型。
- **隐藏项。** 每张卡片默认隐藏点开头的名称。点击「筛选 → 显示隐藏项」或按 Ctrl+H 可以单独切换列表、目录树和搜索结果。重新打开默认隐藏。终端、其他卡片与模型授权不受影响。
- **试用。** Windows 开发命令 `run-folders [x86_64|aarch64]` 使用基础版的独立临时双盘。启动准备阶段只写合成文件和两张视图，实际桌面仍通过原生卡片读写。可加 `--check` 在临时来宾核对双卡收藏联动。退出清除本次试用数据，日常启动从不写入示例。
- **读取。** `volume.status`、`root.get`、`folder.ancestors` 核验卷和层级。`folder.list` 按当前位置列出直接子项和按需展开的树。`query.search` 在选择含子目录时传 `scope=subtree`。每页至多 32 项，支持名称、类型或扩展名、修改时间、字节区间、标签与收藏的交集，并按名称、时间、大小或类型升降序排列。输入中只查本机，确认后保留条件。
- **写入。** 新建文件夹、新建空文稿、重命名、收藏和标签走 `change.plan` 与 `change.apply`，核对节点修订、卷序号和操作回执。跨卡重新查询，保留独立筛选与历史。关窗、最小化、复制视图、单击选中和桌面恢复都不写文件。此入口不删除文件。
- **恢复。** `system.desktop` 新增 `folders` 分区，沿用 `read`、`write`，每个用户最多 32 KiB。每项为 `root,dir,anchor,rect,max,min,icons,tree,sort,desc,type,when,size,fav,deep,query`。Core 分表保存已确认的名称和标签条件，目录和锚点按稳定 ID 解析。只恢复本地视图，未提交输入、历史栈、选中项、文件正文、操作句柄和模型授权均不保存。卷不匹配或原位置失效时保留位置，拒绝自动扩大范围。
- **权限与验收。** 文件夹的白板摘要只有通用标题、角色、几何和窗口状态。没有文件 MCP、正文外发或应用共享。运行 `.\AIOS.cmd test-folders all`，另加 `--orbit` 或 `--linux` 复测对应入口。测试使用临时配对盘和真实来宾界面，详见[文件夹卡片](learning/53-folder-cards.md)。

## 模型工具

[进程内 MCP 目录](../src/conversation_mcp.cpp)在每轮按构建、当前帧、目标、权限和执行阶段组装。模型收到的是当轮的函数名、说明和 JSON Schema。调用按工具回执继续，修复时可收窄到原范围。`capability.list`、MCP 工具列表和卡片可点击事件是三个不同的检查点。

| 提供方 | 函数 | 输入、作用和必要条件 |
| --- | --- | --- |
| `system.launcher` | `linux_app` | 仅有 Linux 运行环境、实际可用的应用和完整授权白板时提供。用户明确要求时单独调用。必填 `action` 为 `open` 或 `close`，`app` 从 `board.linux_apps[].id` 取。可指定 `window` 为当前 `board.windows[].window`，同一应用多个窗口时关闭必须指定。打开优先恢复或聚焦，关闭只请求撤下目标窗口，不终止进程，不替用户确认应用内对话框 |
| `system.launcher` | `dock_card` | 完整授权的白板，单次独立 `action` 为 `show`、`hide` 或 `reset`。显示或重排时可选 `view`、`position`、`preset`、`accent`、`slots`。系统用受信应用目录生成点击目标，模型只编排本次开机的视图。隐藏与复位不接受附加参数。[布局细节与验证](#程序坞和原生-linux-窗口) |
| `app.terminal` | `terminal_style` | 仅在来宾终端服务就绪、当前白板完整且有上下文授权时提供。单独调用，至少给一个字段。`theme` 从 `midnight`、`paper`、`forest`、`solar` 中选，`font_size` 为 10 至 28 的整数磅值，`cursor` 从 `block`、`beam`、`underline` 中选。省略项沿用原值。终端宿主确认本次开机外观后回执，适用于已开窗口及下次打开。不能启动、注入输入、指定路径、读输出或安装应用 |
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

[完整的 25 份函数说明和 JSON Schema](capabilities.tools.json)由[双架构来宾实测](../tools/cross/capability_probe.py)导出。文件按函数名排序，可按 `function.name` 查找。测试用临时盘、模拟模型、空白 Orbit、合成 WebView、真实终端和离线微信，合并不同阶段的函数描述，把临时窗口引用替换为 `<browser>` 和 `<web_card>`。另在不挂载 Linux 运行环境的来宾核对 23 个工具，确认不提供 `linux_app` 和 `terminal_style`。它是开发时的参考文件，运行时仍按当轮上下文重新签发可用的引用与约束。

| 什么情况下查看 | 观察到的差异 |
| --- | --- |
| 串口 `ai share status` 授权下一题 | 开放一次 `system_status`，消费后撤下。授权时不同时开放 Orbit 内部布局、导航、程序坞编排和 Linux 窗口控制 |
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

### 仅限本人操作的 DeepSeek 密钥

联网来宾的完整设置有 `prefs-key` 入口。按 `F6` 进入，云端关闭时也能点顶栏的 `connect-key`。已有密钥的来宾启动时可解锁或取消。此面板由 [受信输入会话](../src/key_dialog.hpp) 独占，只有本机用户可以操作。它不会给 `system.settings` 增加字段。模型、WebView、普通卡片和应用均不能读取密钥、口令或发起保存和解锁。

- `key-field-0`、`key-field-1`、`key-field-2` 分别聚焦密钥、独立口令和重复口令。只接受本机英文键盘输入，Tab 换栏，Ctrl+A 清空当前栏，5 分钟无操作后清空并退出。
- `key-submit` 接收键盘输入的 `sk-` 密钥、12 到 128 位可打印 ASCII 独立口令及其确认。已有记录时仅收口令。采用 [OpenSSL scrypt](https://docs.openssl.org/3.5/man7/EVP_KDF-SCRYPT/) 派生本机加密密钥，用 AES-256-GCM 封装，单独保存到对象分区的 `/data/credentials-1000/deepseek.v1`。不进个人对象表、终端主目录、场景、剪贴板或调试日志。
- `key-cancel` 或 Esc 清空未提交输入。`key-lock` 与 `ai off` 结束当前会话，保留本机密文。`key-forget` 后需在来宾中另点 `key-remove` 才会移除密文。还原虚拟机快照会恢复原有状态，撤销 API Key 要到提供商处操作。
- [来宾密钥服务](../src/local_key.cpp) 与推理后端只在内存中交接。解锁限默认 DeepSeek 目标，不主动提问。UEFI 镜像不从宿主机注入密钥，开发机的独立串口通道仍可用。
- 便携发行镜像使用一块 GPT VirtIO 磁盘，预装 Orbit、WebView、终端和文件服务。通用导入只有主网卡时，终端和用户安装的应用保持离线。[Windows 启动器和 UTM 配置](learning/58-uefi.md)为这些应用提供独立网卡。实验版微信及其资料盘不随镜像提供。用 `.\AIOS.cmd portable-test all` 在两个架构的独立临时盘核对设置、重启、锁定、错误口令和清除。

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
| `terminal` | `/usr/bin/aios-terminal` | `1012` | AIOS 终端，GTK 3、VTE、独立 PTY 和交互式 Bash。支持 Ctrl+Alt+T，Ctrl+Shift+C/V，Ctrl+C 中断，Ctrl 加减和 0 缩放或复位 |
| `app0` | `/app/.entry` | `1013` | 本机确认安装的第 1 个 Linux 图形应用，绑定该槽独立的只读程序树和私有用户目录 |
| `app1` | `/app/.entry` | `1014` | 本机确认安装的第 2 个 Linux 图形应用，绑定该槽独立的只读程序树和私有用户目录 |
| `app2` | `/app/.entry` | `1015` | 本机确认安装的第 3 个 Linux 图形应用，绑定该槽独立的只读程序树和私有用户目录 |
| `app3` | `/app/.entry` | `1016` | 本机确认安装的第 4 个 Linux 图形应用，绑定该槽独立的只读程序树和私有用户目录 |
| `app4` | `/app/.entry` | `1017` | 本机确认安装的第 5 个 Linux 图形应用，绑定该槽独立的只读程序树和私有用户目录 |
| `app5` | `/app/.entry` | `1018` | 本机确认安装的第 6 个 Linux 图形应用，绑定该槽独立的只读程序树和私有用户目录 |

- **本地入口。** [底部程序坞](dock.md)在基础版与 Orbit 的白板上可用。单击四格直接打开 Canvas 应用卡片，拖动卡片顶部可移动，F7 展开快捷栏，方向键选项，Enter 激活，右键或 Shift+F10 管理固定顺序，Esc 返回。Orbit 的 `orbit` 项由内置浏览器提供。窗口总览直接列出内容卡片。我的文件、设置、提醒、资料库复用现有服务。
- **原生窗口控件。** [系统把手](learning/56-launcher.md#原生窗口的顶部)与程序坞共用 L6 窗口管理器。图标和短线可拖动，绿、黄、红依次对应最大化、最小化和正常关闭，悬停显示符号。固定尺寸省略最大化，弹出菜单沿用所属窗口。控件只操作外框，应用内的确认由用户处理。
- **授权与目标。** 表中的受信入口来自[镜像安装目录](../src/linux_catalog.h)。允许本机选择，或在明确的用户请求下经 `linux_app` 按当前目录和窗口身份启动、恢复或正常关闭。启动参数固定。系统通过内置通道传递应用编号、当前窗口引用、区域和输入。Linux 应用不需要 AIOS SDK。模型目录没有任意启动命令，也没有微信业务、截图、读取输入或代发消息的能力。
- **可用视图。** `show` 打开或编辑程序坞卡片。`view` 可选 `apps`（默认应用页）和 `windows`（实时窗口总览，仅系统绑定，不接受预制件或自选槽位）。可选 `position` 包含白板绝对整数 VU 的 `x`、`y`。86 × 53 VU 外框须完全位于顶栏下、底部 10 VU 快捷区上方，和鼠标拖动一样吸附格点或边缘。`hide` 收起，`reset` 恢复默认布局和位置。`open` 打开或恢复原生程序，`close` 仅请求关闭目标窗口。
- **视图与绑定。** [应用卡片](../src/desktop_tools.hpp)用 `board.dock.keys` 提供当次有效入口。布局来自 `grid`、`compact` 或一组定制槽位。每个槽位指定唯一 `key` 和局部整数 VU 的 `x`、`y`、`w`、`h`，可选 `style`（`tile` 至少 12 × 13，`row` 至少 19 × 7）与 `tone`。1–14 个槽位在 80 × 36 内不得重叠，其他入口自动分页。`tone` 和 `accent` 可取 `blue`、`mint`、`violet`、`amber`、`rose`、`slate`。按钮身份、名称、状态和动作由系统提供。打开卡片或改布局不会启动应用。固定顺序与自动收起仍由用户直接设置并保存。
- **动作回执。** `linux_app` 按本轮目录与最新稳定帧核验。窗口位置、可见性、应用公开名称与应用标识可进入上下文，原生窗口内部、客户端标题、对话框文字和终端输入不共享。确认新窗口或恢复时检查已写帧和输入区域，关闭时检查原窗口及命中均消失，背景进程另记。状态不确定时不重发。用 `tools/cross/capability_probe.py all` 验证受检目录、错误目标、程序坞布局、真实窗口和撤权。追加 `--standalone` 验证不带 Linux 卷时没有应用清单、`linux_app` 或 `terminal_style`。用 `AIOS.cmd test-apps all --launcher` 验证本机确认安装的 NetSurf、实际点击和 GTK 对话框。追加 `--chrome` 可用事先放在本机缓存、通过版本摘要校验的 Chrome 替代 NetSurf。两种测试都使用断网的 Linux 客户端和独立文件卷。手动操作无需云端模型。
- **窗口管理。** L6 对已写帧的窗口执行聚焦、拖动、最小化、恢复和请求关闭。有尺寸协商能力的窗口还可缩放和最大化。按窗口代次处理操作，菜单归属其父窗口。关闭须核对该窗口的 `GUI_GONE`、新帧和点击区，连接中断不能确认。`window_closed` 只说明指定窗口已撤下。`app_state` 单列进程状态，含 `starting`、`running`、`background`、`idle`、`exited`、`failed`。应请求撤下末窗并以非零应用码退出时显示 `exited`，不推断程序内业务是否成功。启动失败、信号异常或断线保留 `failed`。输入焦点、像素、标题和账号数据不会写入程序坞配置。
- **验证。** Windows 用 `AIOS.cmd test-dock all` 验证程序坞，用 `AIOS.cmd linux-build all` 和 `AIOS.cmd linux-test all` 构建并验证独立实验盘。运行 `AIOS.cmd test-drag all` 检查高频拖动，`AIOS.cmd linux-test-online all` 验证微信联网、Orbit HTTPS、合成凭据握手与独立盘冷启动。见[离线记录](learning/50-linux-apps.md)及[联网记录](learning/51-linux-online.md)。两种入口的网络与挂载由启动器选择，Core 和 MCP 没有新增微信业务权限。新增 Linux 入口时同时更新本表、受信安装目录、只读卷、运行身份、程序坞和对应的临时来宾测试。

### 文件打开、安装和终端

- 双击文件、按 Enter 或选中后点「打开」。[原生文件预览与安装](learning/55-open-apps-terminal.md)支持 32 MiB 以内的 UTF-8 文本与 PNG/JPEG 图片（最长边 8192 像素，总计至多 1600 万像素）。L6 将选中的节点、节点修订和内容修订交给本地后台读取器。读取使用当前用户的 `system.files` 权限。正文、路径和安装凭证均不交给模型。只读预览、检查安装包与确认安装分开处理。
- `aios-apps` 是来宾安装服务，UID 1019，无网。它只接收封存的文件快照，核对 Debian 格式、架构、解包路径和图形入口。本机确认前重新核对所选文件的修订。限制 512 MiB 压缩包和 1.5 GiB 展开内容。本机单独确认后才写配对文件卷的私有应用区。它不运行维护脚本、不提权、不安装服务、不自动启动、不覆盖已有应用。程序坞按已发布槽位恢复图标，不重放上次的启动。启动由用户点击或明确要求模型调用 `linux_app`。安装指令和确认不向 MCP 开放。
- Windows WA 在有匹配构建时自动复用只读 Linux 卷。Linux 联网版另有独立微信盘。终端的主目录就是「我的文件」，可以直接读写其中的普通文件。Bash 使用镜像自带的 `en_US.UTF-8`，`LC_COLLATE=C` 保持字节排序，`ls` 可直接显示中日文文件名。终端不能访问文件服务的数据库和历史库。安装应用各有独立主目录和公网通道。文件卷不可写时只提供临时终端。离线 Linux 入口保持断网。
- `terminal_style` 由终端提供，按受信模型工具目录核权。同步到 `/run/app/appearance` 的只有三项受检数值，重启复位。窗口关闭时 Shell 随 PTY 结束。终端数据目录随当前文件卷持久保存，默认不落命令历史。用来宾能力探针校验视觉参数、命令拒绝与回执。
- 使用 `AIOS.cmd linux-build all` 构建，`AIOS.cmd test-apps all` 从临时来宾验证。加 `--base` 在基础镜像验证独立预览和安装服务缺失提示，`--online` 分别验证两个联网入口，`--web` 另测 Orbit 下载后打开，`--chrome` 需本地已核验的官方测试包。相关测试不访问日常盘、用户账号或密钥。

#### 本机应用安装消息

[安装通道](../src/app_install.hpp)仅在安装服务与受信桌面之间传递。请求有非零的本轮编号 `token`。预览期间只保留一个候选项，过期后要重新检查。用 `test-apps` 验证取消、确认、无效包、冷启动和重复打开。

| 消息 | 方向和参数 | 处理 |
| --- | --- | --- |
| `Probe` | 桌面 → 安装服务，编号、已封存快照的文件描述符 | 检查格式、架构、容量及已安装目录。只有这条消息可以附带文件 |
| `Preview` | 安装服务 → 桌面，编号、包名、版本、架构、声明大小 | 显示确认页，等待用户操作。包名和大小来自包内元数据 |
| `Cancel` | 桌面 → 安装服务，编号 | 释放匹配的未确认快照 |
| `Confirm` | 桌面 → 安装服务，编号 | 只有本机确认且文件修订匹配时提交。服务解包并核对可执行文件及直接依赖 |
| `Progress` | 安装服务 → 桌面，编号、已解包字节数 | 更新安装页，不发布程序坞图标 |
| `Catalog` | 安装服务 → 桌面，槽位、已安装包信息 | 重启后恢复软件列表，不启动应用 |
| `Existing` | 安装服务 → 桌面，编号、槽位、原包信息 | 保留安装版本和数据。用户可打开原应用 |
| `Done` | 安装服务 → 桌面，编号、槽位、包信息、同步结果 | 已发布安装目录。磁盘同步未确认时另行提示，启动须单独操作 |
| `Failed` | 安装服务 → 桌面，编号、固定错误码 | 显示具体原因，禁止把错误当成安装或运行成功 |

#### 终端外观私有消息

[Wayland 通道](../src/linux_wire.h)只接受外观参数。用 `tools/cross/capability_probe.py` 验证拒绝额外命令、实时切换、关窗时修改和再次打开。两个事件都不携带键盘输入、终端内容或启动权限。

| 消息 | 方向和参数 | 处理 |
| --- | --- | --- |
| `GUI_TERMINAL_STYLE` | 桌面 → 终端，序号、主题编号 0–3、字号 10–28、光标编号 0–2 | 只对终端通道有效。省略的模型参数先补入上次已确认的值，再由终端检查并原子替换本次开机的外观 |
| `GUI_STYLE_SAVED` | 终端 → 桌面，请求序号和写入结果 0 或 1 | 只有匹配请求且写入成功才返回已提交。超时按未确认处理，实际显示另验 |

## 系统输入

[输入框架和测试](learning/52-input.md)适用于基础白板、Orbit 和 Linux 兼容镜像。L6 在[当前输入会话](../src/protocol_input.hpp)处理本地键盘与指针。Core 保留业务写入校验。以下名称是运行时状态和本地事件，均不在 MCP、Core IPC 或模型可绑定的业务端口中。

| 本地事件 | 参数与授权 | 执行者和可用范围 |
| --- | --- | --- |
| `Text` | 已确认的 UTF-8 文本。仅来自本机输入法选词或标点 | 当前焦点的编辑器、WebKit 或 Wayland 应用。组合串、翻页、选词不触发提问、浏览器提交或模拟表单回车 |
| `Copy` | 一次性正整数请求号，来自 Ctrl+C 或 Ctrl+Insert | 当前应用提供选区。阅读回答时 Ctrl+C 可复制整条回答。选区为空时不清空已有剪贴板 |
| `Cut` | 一次性请求号，来自 Ctrl+X 或 Shift+Delete | 当前应用按编辑器语义剪切，原生编辑器可撤销。只读对象不能因此删除 |
| `Paste` | Ctrl+V 或 Shift+Insert 触发，系统把已复制的纯文本交给当前窗口。上次复制仍在等待时，粘贴只对原目标有效，用户输入、切换目标或超时即取消 | 单行原生输入框将换行与制表符折为空格。多行编辑由目标控件决定。粘贴到系统对象字段仍通过原有数据服务保存 |

- **输入源和快捷键**。每次开机从 `English` 开始，Ctrl+Space 或顶栏语言按钮依次切到 `Chinese` 全拼与常用词简拼、`Japanese` 罗马字，再回到英文。候选用 1 到 5、方向键、空格、回车或鼠标选取，PageUp 和 PageDown 翻页，Esc 退回或取消。Ctrl+A 全选，Ctrl+Z 撤销，Ctrl+Shift+Z 或 Ctrl+Y 重做，Shift+方向键扩选。应用内部快捷键按控件支持处理。Alt+Tab 和 Alt+Shift+Tab 在可见窗口间切换，须由宿主把按键传到来宾。
- **Shift 符号与宿主**。本机键盘按美式主键区映射。左右 Shift 各自保持按下状态，配合数字行或标点键输入符号。拼音和日语模式转换部分全角标点。Windows 的 [QEMU 启动器](../tools/cross/vm.py) 只给该次图形进程加载已校验的 [GTK 键盘模块](../tools/cross/gtk_guest_keyboard.c)，解除虚拟机窗口的 Windows 输入法关联。基础版、Orbit 各模式与 Linux 应用实验版共用。模块不接收按键内容，不修改 Windows 语言设置，不开放模型工具。串口、无窗口测试和 Mac UTM 不加载它。
- **边界**。剪贴板由当前图形会话在内存中保留一份，UTF-8 纯文本上限 4096 字节。应用选区只经受检的 `Selection` 或 `GUI_SELECTION` 回复一次，不能查询系统剪贴板。无宿主桥接、历史记录或自动上传。输入球有独立的 256 字节提问限制，资料库查询最多 96 字节。手工粘贴到问题并发送、粘贴到网页、写入备忘录分别沿用提问、网页和系统对象的边界。
- **通道**。原生编辑器与输入球直接处理。独立 App Surface 只在已展示的配置中传输文本。每张 WebView 卡片隔离内部选区，失焦后已发起的复制仍按来源、请求号、配置与时限校验。Linux 镜像按活动窗口路由 `GUI_TEXT`、`GUI_COPY`、`GUI_CUT` 和 `GUI_PASTE`。低权限合成器优先用 Wayland text-input-v3 提交选词。显式粘贴与未启用该接口时的选词都通过一次短期文本数据源传递，失焦即撤回。程序坞固定、应用启动、网络与登录权限不变。
- **Linux 排队与失焦**。切回白板即停止接收旧窗口的新键盘事件，撤回粘贴数据源。已经提交的按键和选词在原窗口按顺序处理，窗口销毁即丢弃。仅在选区请求被先前编辑阻塞时，[合成器](../linuxgui/input.h) 可向 [LinuxHost](../src/linux_host.cpp) 发一条内部 `GUI_COPY_WAIT`。参数为窗口 `id`、当前复制或剪切请求号 `value`、队列剩余等待毫秒数 `code`（1 到 4000）。仅匹配原来源且尚未过期的请求能延长一次。没有正文、没有新增剪贴板读取权。应用收到快捷键后仍须在 1.5 秒内回传。
- **WebView 回执**。离线卡片的受信页面在收到物理 `keydown` 后给本卡片的 [WPE 进程](../orbit/cards-runtime.cpp) 发出无参数 `key-ready`。它只用于在同一焦点内保持按键、输入法上屏和剪贴板命令的顺序，不授予业务权限。等待中的输入最多暂存 128 个事件，处理有进展时重新计时，焦点失效后不重放。多行编辑框的滚动条由[卡片基础样式](../orbit/widget-markup.hpp)绘制，页面内容和已保存对象的所有权不变。离线卡片运行时在输入法提交、剪切或粘贴之后调用镜像内置的 [`WidgetSDK.edited()`](../orbit/widget-sdk.hpp)。它没有业务参数，只在当前绑定有效时通知 `input_done`，携带当前版本和 `device=keyboard`。这条回执只表示编辑命令处理完毕，空操作也会返回，不能代替 Core 写入成功的确认。生成的卡片没有调用脚本的权限。
- **验证**。在 Windows 构建基础版、Orbit 版后执行 `AIOS.cmd test-input all`。测试会在本机模拟服务核对混合文字、显式提交次数和回答复制。另在来宾内核对 Memo 的 21 个 Shift 符号、中日标点的顺序和 Core 修订次数。按[输入诊断](learning/52-input.md#在-windows-检查-shift)核对实体键盘。[GTK 窗口检查](../tools/cross/test_gtk_keyboard.py)单独验证输入法的隔离范围。已构建 Linux 版可加 `--linux` 检查 GTK 与微信离线代理设置的输入框，不登录或保存代理。另有 `AIOS.cmd test-shared all` 和 `AIOS.cmd test-cards all`，分别核对离线转换、原生编辑与窗口传输。Mac 主机用 `make test-input` 验证词典和编辑逻辑，UTM 图形交互另验。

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
| Core IPC | 21 | `system.objects @ guest_runtime` `system.settings @ guest_runtime` `system.desktop @ guest_runtime` `system.files @ guest_runtime` `widget.progress @ guest_runtime` `web.access @ guest_runtime` `system.status @ user` `capability.list @ user` `event.subscribe @ user` `event.unsubscribe @ user` `object.put @ user` `object.get @ user` `object.list @ user` `admin.stats @ admin` `system.reboot @ guest` `system.poweroff @ guest` `clock.alarm.get @ runtime` `clock.alarm.set @ runtime` `session.check_shell @ guest_runtime` `canvas.prefab.save @ guest_runtime` `canvas.prefab.load @ guest_runtime` |
| system.files 操作 | 24 | `change.apply` `change.plan` `changes.resume` `folder.ancestors` `folder.list` `folder.resolve` `node.stat` `operation.cancel` `operation.status` `query.search` `read.block` `read.close` `read.open` `read.range` `root.get` `trash.list` `trash.purge` `version.list` `volume.status` `write.abort` `write.begin` `write.block` `write.chunk` `write.commit` |
| 文件变更动作 | 11 | `mkdir` `create_text` `save_text` `rename` `move` `copy` `tag` `favorite` `trash` `restore` `restore_version` |
| 设置可切换项 | 3 | `dark_mode` `show_grid` `reduce_motion` |
| 设置只读项 | 2 | `wifi` `network` |
| system.desktop 操作 | 2 | `read` `write` |
| system.desktop 分区 | 4 | `dock` `folders` `native` `web` |
| Linux 兼容入口 | 9 | `wechat @ /usr/bin/wechat @ 1010` `gtk @ /usr/bin/gtk3-widget-factory @ 1011` `terminal @ /usr/bin/aios-terminal @ 1012` `app0 @ /app/.entry @ 1013` `app1 @ /app/.entry @ 1014` `app2 @ /app/.entry @ 1015` `app3 @ /app/.entry @ 1016` `app4 @ /app/.entry @ 1017` `app5 @ /app/.entry @ 1018` |
| 程序坞视图动作 | 3 | `show` `hide` `reset` |
| Linux 应用动作 | 2 | `open` `close` |
| 程序坞页签 | 2 | `apps` `windows` |
| 程序坞预制件 | 2 | `grid` `compact` |
| 程序坞槽位样式 | 2 | `tile` `row` |
| 程序坞配色 | 6 | `blue` `mint` `violet` `amber` `rose` `slate` |
| system.settings 操作 | 4 | `downloads_get` `downloads_set` `get` `set` |
| system.objects 操作 | 27 | `action` `add` `agenda` `begin` `calculate` `cancel_delete` `clock` `close` `confirm_delete` `create` `device` `discard` `finish` `geometry` `hide` `inbox` `inspect` `list` `load` `notifications` `read` `recent` `request_delete` `resume` `search` `stage` `summary` |
| widget.progress 操作 | 5 | `bind` `list` `load` `revoke` `save` |
| web.access 操作 | 11 | `back` `bind` `discover` `forward` `navigate` `open` `relayout` `reload` `reserve` `revoke` `stop` |
| MCP 提供方 | 8 | `app.orbit` `app.terminal` `system.canvas` `system.launcher` `system.local` `system.personal` `system.runtime` `system.settings` |
| MCP 函数 | 25 | `aios_retrieve` `canvas_apply` `canvas_discover` `canvas_dismiss` `canvas_inspect` `canvas_layout` `canvas_web_apply` `canvas_web_inspect` `canvas_window` `dock_card` `linux_app` `orbit_controls` `orbit_open` `orbit_status` `system_agenda` `system_calculate` `system_clock` `system_device` `system_object_apply` `system_objects_list` `system_settings_read` `system_settings_show` `system_status` `system_time` `terminal_style` |
| 系统输入源 | 3 | `English` `Chinese` `Japanese` |
| 本机文本事件 | 4 | `Text` `Paste` `Copy` `Cut` |
| 本机应用安装消息 | 9 | `Probe` `Confirm` `Cancel` `Catalog` `Preview` `Done` `Failed` `Progress` `Existing` |
| 终端外观私有消息 | 2 | `GUI_STYLE_SAVED` `GUI_TERMINAL_STYLE` |
| Linux 文本事件 | 5 | `GUI_SELECTION` `GUI_TEXT` `GUI_PASTE` `GUI_COPY` `GUI_CUT` |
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
| 本机密钥界面动作 | 10 | `connect-key` `key-cancel` `key-field-0` `key-field-1` `key-field-2` `key-forget` `key-lock` `key-remove` `key-submit` `prefs-key` |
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
| Orbit 私有下载事件 | 6 | `Offer` `Progress` `Complete` `Failed` `Full` `Invalid` |
| Orbit 显隐条件 | 4 | `busy` `idle` `canBack` `canForward` |
| Orbit 预制件 | 4 | `app/orbit/NavigationBar@1.0.0` `app/orbit/Page@1.0.0` `app/orbit/AddressField@1.0.0` `app/orbit/NavigationBar@2.0.0` |
| Orbit 整体布局 | 3 | `daily` `compact` `reading` |

<!-- /capability-index -->
