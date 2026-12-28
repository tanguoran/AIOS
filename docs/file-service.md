# 个人文件服务 · 第 0 阶段

在带 Linux 运行环境并配对可写文件卷的来宾里，[「我的文件」打开终端的主目录](learning/57-terminal-home.md)。打开卡片和执行 `cd ~` 看到同一棵目录。终端直接使用 Linux 文件，文件服务负责稳定引用、收藏、标签、历史和操作回执。服务内的编辑与历史恢复产生新版本，终端直接写入不会逐次备份。无 Linux 环境的独立卷沿用服务目录。两种模式均可离线使用。

[系统应用与 Core 能力全集](capabilities.md#本机文件服务)列出已经接入的 24 项本地操作和 11 种变更。[第 1 阶段文件夹卡片](learning/53-folder-cards.md)已通过这些操作接入 F5 和程序坞。本文介绍底层服务和只读状态诊断。[只读预览及软件包安装](learning/55-open-apps-terminal.md)使用同一读取能力。项目 AI 检索、附件和向其他 Linux 应用共享见[后续计划](filesystem.md)。终端访问主目录不会开启文件模型工具、正文外发或其他应用的访问权限。

[Orbit 下载](learning/54-orbit-downloads.md)通过受信桌面复用本机写入流和文件夹定位。新建时可在 `write.begin` 加 `"on_conflict":"keep_both"`。两个写入流都看到空目录时，先提交的取得原名，后提交的在最后一个扩展名前加 ` (1)`、` (2)`。接入终端后，默认位置对应 `~/下载`。文件和目录共同占用名称。后缀过长时按普通文件名处理。需要缩短名称时保留完整 UTF-8 字符，结果不超过 255 字节。以 `write.commit` 或同一操作的 `operation.status` 所回的 `items[0].name`、`node_ref` 为准。未指定策略的创建沿用同名拒绝，更新版本不能指定此策略。

## 先在临时机验证

在 Windows 项目根目录使用原生 QEMU。已有镜像可跳过对应的构建命令。

```powershell
.\AIOS.cmd build all
.\AIOS.cmd test-files all
.\AIOS.cmd linux-build all
.\AIOS.cmd test-files all --orbit
.\AIOS.cmd test-files all --linux
.\AIOS.cmd test-home all
.\AIOS.cmd test-files all --expiry-only
.\AIOS.cmd test-files all --transfer-only
.\AIOS.cmd test-files all --linux --transfer-only
.\AIOS.cmd test-capabilities
```

- `all` 依次运行 x86-64 和 ARM64。也可只写 `x86_64` 或 `aarch64`。第二条命令验证基础版。第四、第五条分别使用 Orbit A 和离线 Linux 兼容版，后者额外挂载只读 Linux 应用卷。
- `--expiry-only` 单独验证资源释放，每架构需要实际等待 310 秒。`--transfer-only` 在同一台断网来宾内按块写入，冷启动后按块读回。测试日志中的 `upload` 和 `download` 是客户端与来宾文件进程之间的传输。分别核对独立文件库和接入终端的主目录。两者都共享不可变版本，接入终端的副本另占一份普通文件的空间。清空原件后，检查空间回收并重启核对副本的每一块。
- 每次使用全新的临时对象盘与文件卷。测试不接网卡、密钥通道、宿主目录或用户的微信资料盘。前半部分通过正式桌面和串口查状态。读写和故障部分只在临时启动镜像中把图形客户端换成[测试客户端](../tools/cross/file_client.cpp)，保留正式内核、Core、挂载代码和文件进程。客户端通过真实受信调用链访问文件。故障注入只作用于测试进程及合成文件。
- 日志在 `build/logs/files-<架构>-<base|A|linux>/`。正式控制台输出 `Files state=ready schema=1 free_bytes=…`。读写场景应出现 `FILES TEST OK` 和场景名。正常关机核对文件卷、对象盘转只读和内核断电。两个强制断电场景以随后冷启动读回的版本和回执为准。

### 2026-12-27 · 双架构实测

Windows QEMU TCG 共 124 次来宾启动。每个架构的每个测试命令都从新盘开始。在同一组测试内沿用这套临时卷，以便核对重启后的真实内容。

| 镜像 | x86-64 | ARM64 | 正常开机时文件卷所在设备 |
| --- | ---: | ---: | --- |
| 基础版常规检查 | 20 / 20 | 20 / 20 | `vdb`，排在对象盘后 |
| 基础版空闲回收与文件传输 | 3 / 3 | 3 / 3 | `vdb`，两组分别使用新盘 |
| Orbit A | 19 / 19 | 19 / 19 | `vdc`，排在浏览卷后 |
| Linux 离线兼容版 | 20 / 20 | 20 / 20 | `vdd`，额外带微信测试卷时为 `vde` |

- **正式图形启动 52 次。** 首次挂载、正常重启、只读、未配置、配置后缺盘、重复设备、错卷及断电后只读，共八种。基础版另测对象盘被拔掉后文件卷变成 `vda`，启动脚本拒绝将它挂成对象盘。Linux 版另测五盘布局，在第四个位置接入一块新建的 64 GiB 微信测试卷，文件卷自动移至第五个位置。两种架构的微信测试卷在开机前与关机后 SHA-256 一致。联网启动参数另有单元测试，来宾测试中没有启动联网服务或登录微信。
- **临时客户端启动 72 次。** 六个组合各 11 次，基础版每架构另加 3 次。包括建目录及变更、只读操作、空间不足、写入中断、回执丢失、重启对账、暂停与重启独立进程、内容块损坏、超前格式及缺库。每次均用相同 UID 的其他程序验证拒绝访问。确认令牌的正反例只验证服务端协议。
- **数据核对。** 98 个测试文件经组合筛选得到 43 项，连续七页没有重复或漏项。131,109 字节的二进制跨越两个 64 KiB 边界，核对分块、复制、历史恢复、旧写入冲突和重启后的每个字节。破坏第二块后，读取、复制和经同一内容恢复历史均被拒绝，未损坏的其他版本仍可读取。
- **传输与回收。** 两种架构各用 513 次写入保存 8,388,645 字节。当时的基础版复制后增加的块占用低于 1 MiB。接入终端后的额外占用按普通文件大小另计。永久清除原件，冷启动后从副本逐块核对全部字节和文件结尾。另测 16 个写入流各预留 4 MiB，部分客户端退出，第 17 个流被拒绝。第 123 秒检查旧计划和翻页凭据已失效，写入仍待完成。第 310 秒先直接读取文件系统余量，确认占用已回到初始值的 1 MiB 以内，再向服务核对旧流失效、目录无残留、新请求可用。
- **故障边界。** 每套卷有两次强制中断，合计 12 次。第一轮只写了部分内容，重启后未提交的新文件不可见，原件未变化。第二轮提交后丢弃回复，重启后查到原回执，文件只有一个新增版本。空间不足用临时卷上的 ext4 预分配制造，未填满宿主盘。

### 一份文件的传输用时

在本机 Windows QEMU TCG 的基础版临时来宾中，用同一份 8 MiB 加 37 字节的合成数据计时。两种架构都分配 2 个虚拟 CPU 和 1 GiB 内存。每次只生成或核对一个分块，不在客户端攒出完整的文件。

| 单次测量 | 开始写入到提交 | 冷启动后打开到读完并校验 |
| --- | ---: | ---: |
| x86-64 | 6.825 秒 | 6.023 秒 |
| ARM64 | 7.560 秒 | 5.439 秒 |

计时包含图形客户端与 Core 之间的往返、分块编码和来宾内部校验，不含开机、复制和删除。测试时还有其他虚拟机运行。这些数值只用于估算现阶段的整条调用链开销。目录列表和复制不会这样来回传输完整内容。接入卡片时应把批量传输放在后台，按需读取可见部分，给用户提供进度和取消入口。

## 在开发机上启用

**日常入口不会自行建卷。** 要启用某个配置，先用它正常启动并关机一次，确保已有该配置的对象盘。使用刚构建的开发镜像，按实际架构和入口选择一条命令。没有文件卷时其他系统功能可照常工作。

| 原来的入口 | 显式初始化示例 |
| --- | --- |
| 基础版 x86-64 | `.\AIOS.cmd files-init x86_64 --profile base` |
| 使用云端的 Orbit WA，x86-64 | `.\AIOS.cmd files-init x86_64 --profile WA` |
| 无模型的 Orbit W，ARM64 | `.\AIOS.cmd files-init aarch64 --profile W` |
| Linux 应用离线版，ARM64 | `.\AIOS.cmd files-init aarch64 --profile linux` |
| Linux 应用联网版，x86-64 | `.\AIOS.cmd files-init x86_64 --profile linux-online` |

1. [启动器](../tools/cross/file_disk.py)校验现有对象盘，用固定的离线 x86-64 制盘工具建立 16 GiB 的稀疏 qcow2 卷，内部为 ext4。两种架构的卷分别创建，按实际写入占用宿主空间。实测首次挂载前镜像文件约 8.6 MiB。制盘机的架构和最终运行服务的架构是两个独立选择。若制盘机在进入用户态前遇到特定的 IO-APIC 计时故障，[启动检查](../tools/cross/image.py)会用 [QEMU 指令计时](https://www.qemu.org/docs/master/system/qemu-manpage.html)重试一次。已开始格式化的失败不会重放。日常虚拟机保持原时钟设置。
2. 初始化成功后，用原来的入口重新启动。首次挂载完成建库，用户根下有“文档”“下载”“图片”“项目”。图形版的 AIOS 串口可输入 `files status`。例如初始化 `base` 后，用 `.\AIOS.cmd run x86_64 --base --terminal` 保留 PowerShell 串口，在 `AIOS >` 输入诊断命令。纯串口模式没有图形进程，不能代理这次查询。不在此处打印路径、文件名、正文、引用或确认凭据。
3. 重复执行同一命令只检查已存在的配对。损坏、不匹配、旧盘缺失或正被使用时，保留现状并核对备份。不要删除配对目录试图修复。需要备份时先正常关机，同时保存对象盘和同名的 `.files` 目录。移动到不同设备或复制出新对象盘会改变宿主文件身份，此版未提供重新绑定及迁移工具。

示例路径为 `out/cross/state/x86_64/orbit/WA/objects.img` 和旁边的 `objects.files/`，Linux 联网入口则对应 `linux-online-x86_64.img` 和 `linux-online-x86_64.files/`。后者内有 `volume.qcow2`、`pair.json` 和单写入锁 `lease`。不改变原 32 MiB 对象盘格式、不迁移个人对象、不复用微信资料盘。启动器只在原设备之后加盘。

## 调用链与数据所有权

```mermaid
flowchart LR
    UI["受信图形客户端 · UID 1000"] -->|"system.files · 一次请求"| Core["Core · 校验对端身份"]
    Core -->|"私有套接字 · 按请求编号回传"| Worker["aios-files · UID 1005"]
    Worker -->|"同一事务"| Catalog["SQLite · 目录、版本指针、回执"]
    Worker -->|"暂存、同步、发布"| Data["不可变内容块"]
    Worker <-->|"已接入主目录的卷，私有通道"| Agent["aios-home · UID 1012"]
    Agent <-->|"元数据与受检文件操作"| Home["终端用户主目录"]
    Terminal["Bash · UID 1012"] <-->|"/home/app"| Home
    Shell["串口 files status"] -->|"只查健康状态"| UI
```

- **挂载**　[开机脚本](../board/virt/overlay/etc/aios-data)先挂载对象盘。随后 [aios-files](../src/file_volume.cpp) 用配置里的卷 UUID、VirtIO 设备序列、ext4 卷头与根目录身份标记核对唯一候选。拒绝把对象盘作为文件盘。挂载点为 `/files`，使用 `nodev,nosuid,noexec`。只读设备若需要日志回放，先返回 `recovery_required`，等可写启动恢复。
- **调度**　[Core](../src/core.cpp) 只为当前受信图形进程开放 `system.files`。核对 UID、程序文件身份和原对端存活。[事件循环](../src/server.cpp)用非阻塞私有消息套接字转交，按内部序号投递回复。文件请求等待时普通对象、状态和其他连接继续运行。调用方断开后，迟到的响应不能投到复用的连接。
- **存储**　[服务进程](../src/file_volume.cpp)持有独占锁，根目录限定在 `/files/private`，去掉附加组和特权后以 UID/GID 1005 运行。一个已配对卷目前服务一个本机账户 UID 1000。仅有合法的新卷标志时才能初始化库。缺库、格式超前、配对不符、目录损坏各自报错，不重建原库。重启服务后重新核验身份及数据库。
- **事实**　[目录库](../src/file_store.cpp)在 `catalog.sqlite3` 保存节点、版本、标签、收藏、提交序号和已提交回执。[内容目录](../src/file_bytes.cpp)的文件名由服务生成。连接终端时，用户文件名出现在主目录、私有目录库和短期恢复记录内。请求不接受真实路径、UID、SQL、宿主句柄或卷号。配对防误挂，不提供磁盘加密或跨机身份认证。

- **主目录**　[访问进程](../src/home_agent.cpp)与文件进程通过私有套接字交互。它降到终端用户身份后不持有目录库或 Core 的连接。[主目录索引](../src/file_home.cpp)使用 `home_links` 匹配文件身份、内容修订和原生读流。具体迁移规则见[主目录接入](learning/57-terminal-home.md)。

## 受信客户端接口

[CoreClient::files](../src/canvas_core.hpp)每次接收一份 UTF-8 JSON 对象。`op` 决定参数集合。单请求最多 48 KiB，单回复最多 60 KiB。拒绝多余字段、重复键、超过 10 层嵌套和非法名称。无响应不能当作失败后自动重发。

### 找到文件

1. 调 `root.get` 得到 `node.node_ref`。它代表“我的文件”，不能改名、移动或删除。通过 `folder.resolve` 加 `segments` 定位下级。每次 1 至 24 个名称，根以下总深度最多 64 层。每段按 UTF-8 字节区分大小写，1 至 255 字节，拒绝路径分隔符、点目录和控制字符。父链由 `folder.ancestors` 取得。
2. 用 `folder.list` 查看当前层，或用 `query.search` 配置 `scope=here|subtree` 与非空条件。卡片默认传 `filter.include_hidden=false`，在计算页码和选中项位置之前排除隐藏项，并在子树搜索时跳过点开头的整层。显式开启或省略该字段会保留完整枚举。下面的 `<…>` 由客户端替换为服务返回的本机引用。筛选只查元数据，只有 `read.*` 能读文件字节。

```json
{
  "op": "query.search",
  "folder_ref": "<项目目录引用>",
  "scope": "subtree",
  "filter": {"kind":"file", "extensions":["md","pdf"], "tags":["评审"]},
  "sort": "modified",
  "order": "desc",
  "limit": 12
}
```

[查询实现](../src/file_queries.cpp)支持名称子串 `name`、`kind=file|folder`、末段扩展名列表、标签、`favorite`、字节闭区间 `bytes_min/bytes_max` 和 Unix 毫秒时间区间 `[modified_from, modified_before)`。名称搜索与扩展名只折叠 ASCII 大小写。扩展名任选其一，标签须全部命中。不同字段取交集。排序支持 `name/type/size/modified` 和 `asc/desc`，默认按名称升序，以身份打破并列。

`items` 默认 24 行，最多 50 行。响应字节预算也可能触发分页。若 `more=true`，将 `cursor` 加入原查询继续。目录、历史、废纸篓共用游标规则，120 秒内有效，最多保留 64 个。卷内任意提交都会增加 `seq`，旧页返回 `stale_cursor` 后须重查。`changes.resume` 收到旧 `since` 时返回 `refresh=true`。文件夹卡片按变更序号刷新，当前没有增量推送。

`folder.list` 和 `query.search` 返回 `offset`。如存在上一页，将 `previous_cursor` 的值作为同一查询的 `cursor` 即可反向翻页。恢复时可带 `anchor_ref` 指定滚动锚点的稳定节点 ID，与 `cursor` 互斥。文件服务在同一目录、筛选与排序下用 SQL 窗口函数查出该节点的序号，只取目标页的条目和标签。已移动、删除或不符合条件的锚点只会回到当前查询的第一页。原目录本身不存在仍返回 `not_found`。

[文件夹卡片](learning/53-folder-cards.md)翻页时若旧游标失效，会在卷序号未变时尝试一次续查。只有查询范围、方向以及原页的首尾节点都吻合才继续翻页。含子目录的检索按 `(parent,name)` 索引查每个父目录的子项，避免为每个节点反复扫描所有未删除条目。卷序号或边界变化时优先重新定位当前条目，写入操作不走这条重试路径。

### 一次完成多步整理

```json
{
  "op":"change.plan",
  "actions":[
    {"op":"mkdir","parent_ref":"<项目目录引用>","name":"相机固件","as":"new_cam"},
    {"op":"mkdir","parent_ref":"new_cam","name":"评审","as":"new_review"},
    {"op":"create_text","parent_ref":"new_review","name":"标定记录.md","text":"第一版"}
  ]
}
```

- [预检](../src/file_operations.cpp)执行同一组目录约束后回滚，返回 `planned`、动作数、影响数量、`plan_ref` 和 `operation_ref`。每批最多 32 个动作。目录别名以 `new_` 开始，只在本批后续动作的 `parent_ref` 生效。同名冲突或移入自身后代会拒绝整批，并指出从 0 开始的出错位置。
- 先保留操作号，再以 `change.apply` 加 `plan_ref` 提交。预检有效期 120 秒，最多并存 16 份。卷有变化时整批失效，收到 `stale_plan` 后重新检查当前目标。提交成功返回 `committed`、`seq`、`operation_ref` 和逐项引用、修订。短文本操作限 8 KiB，换行和制表符可用。已有长文件或非文本内容必须走写入流。
- [移入废纸篓、恢复历史](../src/file_mutations.cpp)及永久清除需单独确认。计划内的 `confirmation_ref` 仅交受信客户端，提交时缺失或不匹配会保持 `awaiting_confirmation`，`confirmed=true` 无效。此次验收由临时客户端模拟确认及拒绝。正式确认按钮和交互尚未接入，未来模型不得接触或提交这个凭据。
- `trash.list` 列举回收项。移入目录时立即隐藏所有后代，同时切断旧流。用 `restore` 放回原位置，冲突时显式指定新名称或父目录。永久清除使用独立的 `trash.purge` 加回收项身份及 `node_rev` 生成确认计划。仍被其他版本或副本引用的内容继续保留。关闭视图不调用任何删除动作。

### 写入、读回和冲突

文件内容和目录状态各有修订。`node.stat` 返回 `node_rev`、文件的 `content_rev` 或目录的 `children_rev`。改名不使正在写入的内容版本过期，换父目录、移入回收区或移动上级目录会使旧流失效。两份编辑同时基于版本 1，先提交者得到版本 2，后提交者收到 `stale_content` 和 `current_rev`。编辑器应保留自己的草稿，供用户比较或另存。

| [本机流](../src/file_transfer.cpp) | 客户端必须做的事 |
| --- | --- |
| 新建或更新 | `write.begin` 给出总字节数及 `parent_ref, name` 或 `node_ref, base_rev`。保存返回的 `operation_ref` 和 `stream_ref`。总长度上限 16 GiB，实际还须满足可用空间、校验和预留 |
| 发送 | `write.chunk` 用连续 `offset` 和十六进制 `hex`，单次最多 16 KiB 原始数据。按 `received` 确定下一段位置。空文件跳过分块 |
| 大文件 | `read.block` 和 `write.block` 复用流、权限、偏移、长度和完整性校验，单次上限由 `max_block` 给出，目前是 1 MiB。Linux 受信客户端经 Unix 域套接字额外传一个匿名内存文件。读缓冲区与整个快照等长并固定大小，按 `offset` 定位。写入块独立、等长且已封存。其他操作不接收文件描述符。 |
| 完成或放弃 | `write.commit` 核对总长度、当前父链和版本，再发布新版本。`write.abort` 丢弃暂存。`operation.cancel` 可取消尚未执行的计划或写入流，不能撤销已完成的提交 |
| 读取 | `read.open` 指定 `node_ref` 和可选 `version_ref`，绑定受校验版本或终端原生文件描述符。原生文件读取期间修订变化会返回 `stale_content`，重新打开后再读。`read.range` 给出偏移和 1 至 16384 字节的长度，按 `hex` 和 `eof` 读到结尾。`read.close` 释放。读写流合计最多 16 个，闲置 300 秒失效 |

[字节层](../src/file_bytes.cpp)用受限的 `openat2` 打开内部文件。先预分配空间，留出至少 2 MiB 余量，每 64 KiB 写一个 CRC-32。写完同步文件、用禁止覆盖的改名发布，再同步目录。最后一次 SQLite 事务同时写版本指针、修订、变化序号和操作回执。每次读取校验涉及的完整块，复制和恢复在链接前检查大小及首块。校验用于发现意外损坏。服务内复制可复用版本库中的内容块。连接终端时，每一份名称对应自己独立的普通文件，另占主目录空间。后续编辑互不影响。

**中断后先查回执。** 查 `operation.status` 并带原 `operation_ref`。已提交的回执和版本一起持久化。收到 `unknown` 时重新读取当前版本核对，禁止盲重发。崩溃后不恢复打开流、计划、确认或游标。服务重启先核验数据库，再清理无引用的内部暂存和内容。服务内删除须经回收与清除。终端 `rm` 按普通 Linux 规则直接生效，索引在发现文件消失后撤下该文件引用、标签及历史，不会重新生成文件。长期版本保留策略、宿主物理盘耗尽、跨机备份恢复、Mac UTM 仍需独立验收。

## 状态与故障定位

在项目根运行 `.\AIOS.cmd debug x86_64 aios-files` 或 `.\AIOS.cmd debug aarch64 aios-files`。调试器自动创建临时对象盘和新文件卷，断在 [FileStore::initialize](../src/file_store.cpp)。`bt` 从内向外能看到 `initialize → FileStore → serve → main`。用 `.\AIOS.cmd check-debug all aios-files` 可无窗口核对两种架构的断点，日志只输出代码位置和调用栈。日常实例不开放该端口。

| 信号 | 如何理解与处置 |
| --- | --- |
| `no_volume`、`no_device` | 未选择卷或未发现设备。先核对架构、实际启动配置和配对目录。对象盘缺失时文件服务也不会启动 |
| `ambiguous_device`、`wrong_volume`、`wrong_identity` | 多个候选或身份核对不通过。停止本次挂载，核对原配对信息，避免把其他盘当成目标 |
| `read_only`、`recovery_required` | 启动器保留 Windows 上 `volume.qcow2` 已有的只读标记。正常只读卷可以读取原记录。若只读设备存在未回放的日志，在可写模式正常恢复前暂停文件功能 |
| `home_unavailable`、`home_changed` | 用户目录访问进程不可用或实际根身份变化，核对原配对卷和目录所有者，避免重新导入 |
| `migration_required`、`no_space` | 合并需要可写卷及普通文件副本的空间。保留原版本，释放空间后再检查卷状态 |
| `denied`、`home_limit` | 无权列出、进入或清理当前目录，或单次枚举超过 100000 项。服务不会把未完成的扫描当作文件被删除 |
| `no_catalog`、`schema_mismatch` | 已有卷缺少目录库，或当前版本不能识别目录格式。保留卷和配对，检查备份及运行版本，禁止建空库替代 |
| `no_space`、`incomplete` | 前者需保留原稿并处理空间，后者需按已接收长度继续传输或放弃本次写入 |
| `stale_target`、`stale_content`、`stale_plan` | 父链、内容修订或预检基础发生变化。重新查询同一身份，保留尚未保存的编辑 |
| `corrupt` | 校验失败时拒绝返回该段数据。本次服务生命周期内，其余副本或历史引用也不能继续使用已发现损坏的内容。可读的其他版本仍可使用。重启后重新按需校验 |
| `worker_unavailable` | 独立进程意外退出。Core 保留其他功能，后续新请求可以重启服务。旧请求只按原操作号查询 |
