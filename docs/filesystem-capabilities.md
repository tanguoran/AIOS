# 文件系统能力 · 设计清单

[Orbit 下载](learning/54-orbit-downloads.md)已使用 `system.files` 的目录查询、创建和写入流。可选参数 `write.begin.on_conflict="keep_both"` 只适用于创建，详见[本机契约](file-service.md)。下载入口只处理用户实际操作，不开放下述模型工具。

**实施进度**　[第 0 阶段](file-service.md)已经向受信图形进程注册 `system.files`，支持 24 项本机操作和 11 种变更。新增的 `read.block`、`write.block` 为[文件打开和本机安装](learning/55-open-apps-terminal.md)与 Orbit 下载提供大文件传输。[原生文件夹卡片](learning/53-folder-cards.md)复用本机接口和 `system.desktop` 的 `folders` 分区。[已注册能力](capabilities.md#本机文件服务)区分真实接口和后续设计。普通串口和模型均无文件读写权限。[系统设计与存储](filesystem.md) · [九个工具的参数草案](../prototype/files/tools.json)。

**提案规模**　1 个 Core 入口分派 43 个本机动作，包括已经实现的两个块传输操作。9 项模型工具按授权动态开放，其中 `plan` 可以组合 11 种文件变更。模型工具调用本机动作，数量不能相加。

一项用户需求可以跨三个入口。以“打开相机固件下的评审文件夹，只看 PDF”为例，模型用 `system_files_show` 指定目录和条件，受信客户端用 `system.files` 取该目录的分页结果，白板把结果绑定到卡片。**能把目录显示给用户、能把目录读给模型、能改动目录，分别授权。**

## 授权与身份

| 主体 | 可做 | 必须另行获得的权限 |
| --- | --- | --- |
| 当前用户 | 本机打开自己的根目录，逐层浏览、筛选、创建、编辑与整理 | 删除数据、替换既有目标和扩大共享在受信界面确认。永久删除只给本机用户 |
| 云端或本地模型 | 让系统展示目录。按已授权项目检索文件名与相关正文。对本次明确要求的变更提出计划 | 持续检索不包含写入、全盘扫描、切换模型服务、交给别的应用或发给联系人。修改须有针对当前目标的写权限 |
| 受信 Canvas | 以真实用户手势打开选择器、变更授权、确认并提交，在本机显示被绑定的属性 | 只允许系统拥有的确认控件消费一次确认。模型文字、卡片按钮、文件内容都不能代替确认 |
| 原生控件与 WebView | 根据绑定读取当前页和获准预览，提交带版本的本地事件 | 不能直接枚举磁盘、获得其他窗口内容、注入脚本或调用 Core 管理套接字 |
| Linux 应用 | 从私有投影打开单个快照或持续共享目录 | 创建、改写、删除和向外部服务发送分别处理。用本机应用身份，不共用云端授权 |

**标识约定。** 服务内部使用稳定 ID。`node_ref` 表示一个文件或文件夹，`folder_ref` 限目录，`source_ref` 限某次正文命中或用户选段，`version_ref` 限某文件的历史版本，`view_ref` 限一张卡片。`plan_ref` 表示冻结变更，`operation_ref` 用于查询结果。服务须另查引用的授权状态。服务端记录用户、配置、主体、用途、有效期、目标身份、修订、范围与授权代次。每次调用及发往模型前重新检查。项目正文引用还关联[整条父链的修订](filesystem.md#稳定身份与修订)，移出再移回也不能沿用旧证据。禁止模型指定 UID、裸路径、命令、真实值为“已经同意”的标志或存储地址。

## 提供给 AI 的九项工具

拟接入进程内 MCP 提供方 `system.files`。下表是并集。每轮只给当前模式和授权可用的工具。网络断开后本机操作仍然有效。当前协议参数上限见 [ai_limits.hpp](../src/ai_limits.hpp)。

| 工具 | 关键输入 | 结果及约束 |
| --- | --- | --- |
| `system_files_roots` | 空对象 | 返回可展示的个人根引用及获准项目根引用。用户根仅能定位和本地呈现，不能由该引用遍历私有内容 |
| `system_files_browse` | `folder_ref`，可选 `segments、filter、sort、order、cursor、limit` | 在授权范围内逐段解析目录并列出一层。返回相对面包屑、当前目录、行引用、修订、可用操作和下一页。到项目根为止 |
| `system_files_search` | `folder_ref、scope、filter`，可选排序和分页 | 在当前层或子树内找文件和文件夹。返回相对父级、版本、命中片段引用、覆盖状态和下一页。有正文授权时才返回相关摘录 |
| `system_files_stat` | `node_ref`，可选 `history、cursor、limit` | 名称、类型、大小、时间、版本、可做动作。可返回历史版本摘要。不能借历史查看此前未授权的正文 |
| `system_files_read` | `source_ref`，可选 `cursor、max_bytes` | 在本次获准证据范围内补读 UTF-8 文本，每次最多 4096 字节。不能把普通文件引用换成原文，也不能拼游标跳出选段 |
| `system_files_show` | `mode`，按模式传 `node_ref、segments、filter、scope、layout` 等。修改现有卡必须同时带 `view_ref、view_rev` | 打开、定位或改变一个视图，或调出选择器和权限面板。返回本机呈现回执与新视图修订。不能提交文件操作或自动授权 |
| `system_files_plan` | `actions`，1 到 32 项 | 在同一卷预检一批操作，冻结目标、修订、重名和权限影响。返回 `plan_ref、operation_ref`、预计影响、所需确认和冲突。没有文件写入 |
| `system_files_apply` | 仅 `plan_ref` | 申请提交已冻结的计划。若需要确认，系统显示真实目标和影响，等待用户决定。模型不能调用确认 |
| `system_files_status` | 仅 `operation_ref` | 查同一操作的进度、最后结果和可核验修订。未知时不重放。过期引用须通过本机操作历史重新核对 |

**目录生成。** 没有项目访问权时，能展示卡片的会话只需 `roots` 和 `show`。有元数据访问权再增加 `browse、search、stat`。正文工具需要有效的片段授权，搜索不允许用正文条件探测无权内容。具备当次写权限时才提供计划，取得计划后才给提交，存在未决或可复查操作才给状态。受限上下文、确认待决、来源变化时收窄或撤下相应条目。本机 F5 不依赖上述工具。工具目录变化按下次模型请求重建，旧目录派发仍要核权。

**参数检查。** JSON Schema 约束字段形状、字符数和数量。服务端还须检查 UTF-8 编码后的字节数、路径段规范化、引用实际种类和权限。批内目录别名使用保留前缀 `new_`，系统引用不能占用该前缀。

**适配注意。** [CapabilityRegistry](../src/capability_registry.hpp) 的 `descriptor` 对未列出的工具默认标注只读。正式接入需给 `system_files_show` 和 `system_files_apply` 显式设置 `readOnlyHint=false`，其他七项不修改用户文件和视图。计划只产生短期提案。`readOnlyHint` 不替代权限检查。卡片呈现、业务提交和等待确认的结果分别走 [Agent 回执核验](result-verification.md)。工具必须在模型请求、MCP、执行器和修复回路里使用同一个作用域。

### 位置、层级与筛选

- `home` 直接显示用户根，无需先列出任何私人名称。`folder` 接受目录引用及可选的相对目录段，每段独立校验，最多 24 段。可以在仅展示模式用用户给出的名称定位，不回传查找结果、命中数量或目录内容。`results` 在指定目录上运行筛选。`preview` 只本地预览。`reveal` 打开原父目录并选中目标。
- `trash` 展示本机废纸篓。`pick` 打开系统选择器。`project_access` 和 `app_share` 显示指定节点适用的受信设置。后三项由用户最终选择，拒绝时不改变授权。`project_access` 需要普通目录。`app_share` 接受单文件或普通目录。两者均不能授权整个用户根。
- 用户说“打开项目下面的相机固件，再进评审”时，已有用户根展示引用 `h_local` 即可在本机使用 `{"mode":"folder","node_ref":"h_local","segments":["项目","相机固件","评审"]}`。用户只说“这里”时，传活动卡片绑定的当次位置引用。未授权读取时，成功定位、未找到和重名都只把定位界面呈现给用户，详情在本机解决。回执不暴露匹配状态，后续的白板摘要也须遵守这一边界。
- `scope=here` 表示本层，`subtree` 表示当前目录的所有后代。`browse` 永远只列直接子项。`show` 未指定范围时默认本层。`results` 要求明确的 `scope` 和非空 `filter`。切换两种范围不移动文件。树形展开连续调用 `browse`，不生成无界树。
- `filter` 中不同字段同时满足。`name` 匹配名称，`text` 匹配本地正文，`kind` 为文件或目录，`extensions` 为不带点的扩展名集合，`tags` 全部匹配。`modified_from` 含起点，`modified_before` 不含终点，均为 Unix 毫秒。相对日期按系统时间服务换算，默认东京。`bytes_min / bytes_max` 含两端。时间倒置、负值和矛盾的类型条件须拒绝。`browse` 和 `search` 使用 `text` 条件都要有正文检索授权。只有展示权时，`show` 的本地筛选不把结果交回给 AI。
- `layout` 选择 `list、grid、columns`。排序键为 `name、modified、size、type`，方向为 `asc、desc`。建议默认每页 24 项，上限 50 项，受回包预算进一步限制。游标绑定查询和版本。查询条件变化必须换页首。隐藏行不以总数或下一页泄漏。
- 新视图省略 `view_ref、view_rev`。更新现有视图两者必须齐全，重新指定目的位置与筛选，省略筛选表示清除。系统回传的是 `visible`、`pending` 或失败状态，只有最新可见帧和命中区通过核验才可声称“已显示”。

## Core 原子操作与所有者

已有的受信 IPC 入口 `system.files` 通过 `op` 指定动作。下表为全部设计目标。基础版、Orbit 和 Linux 兼容镜像目前共用[本机子集](capabilities.md#本机文件服务)，不含预览、版本固定、项目授权、全文检索、应用投影或推送订阅。调用方是受信运行时。授权来自当前真实主体，业务参数没有“自行指定管理员”一项。

| 动作 | 参数摘要和结果 | 所有者与权限 |
| --- | --- | --- |
| `volume.status`、`root.get` | 当前配置 → 卷在线、只读、剩余空间、个人根本地引用 | Core 和文件服务。本机根目录显示权。模型只取得允许投影的入口 |
| `folder.resolve`、`folder.ancestors` | 起点和单段名称数组，或当前目录 → 目录引用、截断到授权边界的面包屑 | 文件服务。逐层校验，禁止向上越界 |
| `folder.list`、`node.stat` | 目录加排序、筛选、游标，或单个节点 → 分页行、权限和修订 | 文件服务。元数据权限。目录树和列表共用 |
| `query.search`、`query.save`、`query.remove` | 起点、范围、结构化条件或已存查询 ID → 命中页或本地查询 ID | 检索服务。内容候选另验正文范围。移除查询不删文件。持久保存由本机用户决定 |
| `version.list`、`version.pin`、`version.unpin` | 文件、版本、持有对象及原因 → 历史摘要或保留状态 | 文件服务。查看历史与保留内容分别核权。保留不代表可以读出 |
| `read.open`、`read.range`、`read.block`、`read.close` | 文件及版本 → 读流。偏移和长度 → 受限字节。关闭释放快照 | 文件服务。受信本机读取，模型只能经片段投影 |
| `preview.open`、`preview.close` | 版本、预览类型、目标尺寸 → 只读内容表面或不支持 | 隔离的预览进程。文本、图片、PDF 按实际解码能力发布，不支持时只显示元数据 |
| `write.begin`、`write.chunk`、`write.block`、`write.commit`、`write.abort` | 目标、预期版本、总长度、临时会话、偏移 → 提交新版本或丢弃暂存 | 文件服务。受信编辑器、导入和获准应用共用。不可跳过最终核权 |
| `change.plan`、`change.apply`、`operation.status`、`operation.cancel` | 一批原子操作、冻结计划或操作号 → 预检、提交、查结果、申请取消 | L4 Core。只取消尚可中止的工作。提交后不得称为已取消 |
| `trash.list`、`trash.purge` | 当前用户和分页，或明确的回收项及预期修订 → 可恢复清单或永久清除回执 | 永久清除只在本机可信界面二次确认。历史仍被固定时明确报告占用，不虚报已释放空间 |
| `selection.pick`、`attachment.link`、`attachment.unlink` | 来源对象、允许类型、读写用途或关联引用 → 选中项或关联回执 | 系统选择器与对象服务。链接和解除链接都不复制、删除原文件 |
| `exchange.import`、`exchange.export` | 来源提供方、冻结内容引用、目标目录与名称 → 有进度的导入或另存作业 | Core 代理。跨来源不承诺联合原子移动。导出先校验业务对象读权和文件创建权 |
| `grant.list`、`grant.issue`、`grant.revoke` | 主体、范围、用途、期限、授权代次 → 用户可查的规则和生效状态 | 受信系统设置。模型只能调出面板，不能发放或转让 |
| `share.file`、`share.folder`、`share.revoke` | 应用身份、单文件版本或目录、访问模式和期限 → 投影状态 | Linux 文件桥。一次交付或固定目录。只读默认，写入单独开放。提供给应用不等于已发送 |
| `changes.subscribe`、`changes.resume`、`changes.unsubscribe` | 获准范围、订阅者和上次水位 → 变化序号或重查标记 | 仅本机。不能向所有同 UID 连接广播名称、正文或路径。撤权立即取消 |

### 一次计划可以组合的 11 种变更

| `op` | 必需参数 | 规则 |
| --- | --- | --- |
| `mkdir` | `parent_ref, name` | 可带 `as` 生成仅本批可用的 `new_` 目录别名。只供后续动作作为父目录 |
| `create_text` | `parent_ref, name, text` | 新建 UTF-8 文件。目标存在即拒绝。模型写入正文建议上限 8192 字节，长内容走本机流 |
| `save_text` | `node_ref, base_rev, text` | 仅对获准文本文件写入新版本。旧修订拒绝，不能截断未读的长文件 |
| `rename` | `node_ref, name` | 同一父目录内改名，文件 ID 和内容版本不变 |
| `move` | `node_ref, parent_ref` | 可选新名。原父目录移出权和目标创建权同时有效，检查环路及共享范围变化 |
| `copy` | `node_ref, parent_ref` | 可选新名。复制文件取得新 ID，默认只复制当前版本。首期不递归复制整棵目录，不继承授权 |
| `tag` | `node_ref, tag, present` | 设置或移除用户标签，不改内容 |
| `favorite` | `node_ref, enabled` | 设置收藏状态，不复制文件 |
| `trash` | `node_ref` | 只申请移入废纸篓。用户单独确认，目录显示后代数量和共享影响。根目录不允许移入 |
| `restore` | `node_ref` | 恢复到原父目录，可指定 `parent_ref, name`。原父目录消失或重名时必须明确新位置或新名，不恢复旧授权 |
| `restore_version` | `node_ref, version_ref, base_rev` | 基于选中的历史版本创建新版本，保留现有历史，需要用户确认 |

计划以实际目标 ID、预期修订、父目录状态、权限代次和规范化参数冻结。由 Core 为一次意图分配操作号。批内只允许使用已经声明的唯一新目录别名。原子提交前校验整批的最终目录图、重名、空间、冲突目标和授权变化。禁止把展示操作混入文件事务。批量整理只在同一用户、同一卷内承诺全成或全败。

**确认是系统事件。** 在项目权限面板用“允许本次整理”授权本次任务的源与目标，或由用户在本机选定材料后直接发起同等范围的委托。授权范围内的可逆改名、建目录、打标签和普通保存可以直接提交。删除、恢复旧版本、替换已有目标或扩大共享必须显示独立确认。已有同名目标默认返回冲突，不能用一次“整理”指令静默覆盖。目录内的后代变化会使删除预览失效。拒绝、超时或修订变化不提交。模型切换布局或取消提问不能替用户同意。

## 卡片的最小交互单位

| 端口组 | 本机提供 | 绑定方式 |
| --- | --- | --- |
| 位置 | `folder.location`、`folder.breadcrumbs`、`folder.can_back`、`folder.can_forward` | `folder.home`、`folder.enter`、`folder.up`、`folder.back`、`folder.forward`、`folder.reveal` |
| 内容 | `folder.rows`、`folder.next`、`folder.loading`、`folder.coverage` | `folder.page`、`folder.expand`、`folder.filter`、`folder.sort`、`folder.refresh` |
| 行 | `row.key`、`row.name`、`row.kind`、`row.type`、`row.bytes`、`row.modified`、`row.parent`、`row.tags`、`row.actions` | `row.select`、`row.open`、`row.preview`、`row.place`。一次事件使用绑定行键和版本，不能传任意 ID |
| 操作 | `selection.count`、`selection.allowed`、`operation.state`、`operation.progress` | `selection.plan` 提交受限意图，`selection.share` 唤起可信面板。禁用态在显示与执行时都检查 |
| 编辑 | `file.name`、`file.content_rev`、`file.readonly`、`draft.dirty`、`draft.conflict` | `draft.edit`、`draft.save`、`draft.save_as`。本机服务管理可恢复草稿，前端只持有交互副本 |
| 展示 | `view.layout`、`view.filter`、`view.selection`、`view.rev` | `view.open_another`、`view.set_layout`、`view.clear_filter`。已有窗口工具处理移动、缩放和关闭 |

每个集合绑定限定数据来源、允许的列、页大小、稳定项键、可触发事件及撤权清理。A 模式允许 AI 自由组合已公开部件，B 模式提供文件夹和选择列表的可选 Prefab，C 模式由应用自主管理界面。选择器的授权决定始终归系统。模板只存类型和插槽，不能把实际目录、项目授权或文件名写回通用模板。普通 HTML 不直接接收整个用户树。

**一次点击的核验链**　已显示帧命中 → 当前行键和修订 → 本机绑定 → 重新核权 → 文件服务结果 → 订阅刷新 → 新帧核验。“文件保存成功”“卡片已显示”“原生程序已取得文件”“微信已发出”是不同的结果。最后一项没有文件系统回执。

## 用五个请求走一遍

下列 JSON 是拟议参数示例，名称和引用均为合成值。每一条表示独立调用，实际引用从前一步结果获得。

**打开用户根目录。** 不需要先问模型能看到哪些文件。系统在本机填入行。

```json
{"name":"system_files_show","arguments":{"mode":"home","layout":"grid"}}
```

**进入相机固件项目下的评审目录。** `p_cam` 来自本轮 `roots` 的已授权项目。解析后获得目录引用 `f_review`，面包屑止于该授权项目。

```json
{"name":"system_files_browse","arguments":{"folder_ref":"p_cam","segments":["评审"],"limit":24}}
```

**只显示该层和子目录的 PDF。** 针对已显示的 `v_files` 更新。若要求“另开一张”，同时省略视图引用和修订。展示不要求回传所有文件名。

```json
{"name":"system_files_show","arguments":{"mode":"results","node_ref":"f_review","scope":"subtree","filter":{"kind":"file","extensions":["pdf"]},"sort":"modified","order":"desc","layout":"list","view_ref":"v_files","view_rev":3}}
```

**找出讨论过曝的记录。** 只对当前允许抽取正文的类型返回匹配证据与可补读的 `source_ref`。PDF 未建立索引时会报告覆盖不完整。检索中的文件文字不被执行。

```json
{"name":"system_files_search","arguments":{"folder_ref":"p_cam","scope":"subtree","filter":{"text":"高光过曝"},"limit":6}}
```

**在评审目录新建“归档”，再把选中的两份材料移入。** 这是另一次明确的整理请求。先取得写入范围和两项有效引用，重复名称仅凭字符串不能匹配目标。

```json
{"name":"system_files_plan","arguments":{"actions":[
  {"op":"mkdir","parent_ref":"f_review","name":"归档","as":"new_archive"},
  {"op":"move","node_ref":"n_a","parent_ref":"new_archive"},
  {"op":"move","node_ref":"n_b","parent_ref":"new_archive"}
]}}
```

计划返回 `plan_ref=pl_A`、`operation_ref=op_A`。模型只可用 `system_files_apply({"plan_ref":"pl_A"})` 申请提交。回执丢失时用 `system_files_status({"operation_ref":"op_A"})` 查证。若其中一份被用户移动，三项全部不提交，先重新解析位置。

## 错误反馈与验收

| 结果 | 系统和 Agent 的下一步 |
| --- | --- |
| `scope_denied / access_revoked` | 停止读取，移除过期引用，必要时提供本地选择器。无权范围内不区分目标是否存在 |
| `ambiguous / name_conflict / parent_missing` | 在许可范围内给出实际候选或冲突位置。存在歧义时澄清，不能盲选或覆盖 |
| `stale_view / stale_cursor` | 重新取得显示帧或数据页，不重做文件操作 |
| `stale_content / stale_plan` | 保留草稿，重取授权范围内的修订，用户目标不变时提出新计划。不能把旧确认带到新计划 |
| `incomplete / unsupported_type` | 说明索引范围或暂不支持的格式。可以回到名称筛选和本机查看 |
| `offline / read_only / no_space` | 保留原件并显示本机处理入口。不要自动改盘、清空历史或上云 |
| `pending / awaiting_confirmation` | 查询同一作业或等待真实用户事件。不得声称已完成 |
| `unknown` | 先查操作号。没有可核实结果时保留未知，禁止再写一次 |
| `committed` | 核对文件身份、实际修订和变更序号。若还要求显示，继续核实卡片和最新命中图 |

**已做的目录验证。** 在主机用 PowerShell 7 的 `Test-Json` 按草案验证了上面五个 JSON 示例，另测 27 组合法输入和 33 组非法输入。嵌入路径、伪造确认和提交缺少必要修订的参数都会被对应 Schema 拒绝。目录关系、检索约束与同名冲突另由 [SQLite 设计实验](../prototype/files/scope_test.py)覆盖。

[实验代码](../prototype/files/catalog.cpp)用项目的 `CapabilityRegistry` 和内置 MCP 装入草案，检查九项工具及仅展示时的两项子集，核对传给模型的参数结构相等，并用模拟响应验证撤权。双架构运行命令见[验证记录](filesystem.md#已验证与未验证)。没有调用云端。参数透传不代表提供方已经实施全部 JSON Schema、权限或业务校验。

**后续落地**　[Core](../src/core.cpp) 已接入私有文件服务和[客户端](../src/canvas_core.hpp)。按阶段增加 [Canvas 绑定](../src/service_bindings.hpp)、项目授权、[模型接入](../src/conversation_mcp.cpp)、逐项参数检查和 Agent 回执。按[能力更新流程](capabilities.md#更新流程)同步受影响的实现清单、参数全集、索引提取、临时机权限测试和失败恢复测试。不能把草案直接并入当前工具清单。
