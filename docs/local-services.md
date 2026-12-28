# v0.0.7 本机系统服务

完整注册名、模型工具和可绑定端口见[能力全集](capabilities.md)。顶栏 **设置 F6** 与 [AI 按项展示](learning/48-settings-keypad.md)共用同一份本机偏好。切换外观不会重建业务对象。

在 Windows 上双击已配置模型的 [AIOS.cmd](../AIOS.cmd)。用 `/` 提出需求，点顶栏的 **提醒 F4** 查看到期记录和本机日历，点 **资料 F5** 找回关闭的卡片或查看从未打开过的记录。输入框收起、模型断开时，顶栏仍可使用。当前虚拟机如果还在运行，先正常关机。换架构或换模式会使用另一块对象盘。

| 入口 | 适用场景 |
| --- | --- |
| 双击 `AIOS.cmd`，或 `.\AIOS.cmd run x86_64 --orbit WA --deepseek` | 在已配置的日常机让 AI 创建记录和界面 |
| `.\AIOS.cmd run x86_64 --orbit WA` | 用同一架构、同一模式的原对象盘，不注入模型密钥。可以查日历、查资料、操作已保存的卡片。Orbit 浏览服务仍可联网 |
| `.\AIOS.cmd run aarch64 --orbit WA --deepseek` | 使用 ARM64 的独立 WA 对象盘。去掉 `--deepseek` 可以在这块盘上重试本机功能 |

不要同时用同一对象盘启动两台虚拟机。单独双击 `AIOS-Orbit.cmd` 或 `AIOS-Orbit-ARM64.cmd` 会进入 W 模式，不能用它查 WA 盘的记录。旧盘首次打开时会自动迁移到新版数据库，升级后请继续使用新版镜像。

日程和提醒可以先保存、以后再画。比如先说“帮我在东京时间 2030 年 1 月 16 日上午九点半安排半小时评审，提前十五分钟提醒，暂时不用画”。接着说“评审改到十点”，最后说“做成日程卡，旁边放东京和纽约的时钟”。英文键盘可用 `Schedule a review on 2030-01-16 from 10 to 11 in Tokyo. Show it with live clocks for Tokyo and New York.`。来宾图形输入目前以英文为主。中文可从受信第一串口用 `ask` 输入。

## 上手试用

可以在来宾里按 `/` 后输入下面的英文。每行是独立的需求，模型自行决定具体布局。找回卡片时请沿用原来的架构和运行模式。

| 想试什么 | 可以直接输入 | 如何核对 |
| --- | --- | --- |
| 月历 | `Compare January 2030 in Tokyo and New York. Just give daily counts, no titles.` | `F4` → 月历。点日期查看东京当天的各项安排，标题只在本机显示 |
| 日历与空档 | `Schedule a review tomorrow 10 to 11 in Tokyo. Save it without a card.` | `F4` → 日历 → 后一天。再问 `When am I free that day between 9 and noon?` |
| 两处操作同一条提醒 | `Remind me tomorrow at noon to return a book. Give me a checkbox.` | 在日历里点完成，回到白板检查同一个勾选框 |
| 跨时区闹钟 | `Set an 8 AM weekday alarm in New York starting tomorrow. Give me a switch and a live New York clock.` | 关闭开关，在资料库检查闹钟。工作日按纽约时间计算 |
| 后台计时 | `Start a five minute tea timer and show a countdown.` | 关卡片后等几秒，按 `F3` 重开，剩余时间应该更短 |
| 秒表 | `Give me a stopwatch with start, lap, pause and reset buttons. Show lap count, per-lap time and cumulative time side by side.` | 断开模型后仍可分圈和复位。第二圈的累计时间应为前两圈用时之和 |
| 笔记与清单 | `Make a packing checklist with passport and keys and an editable memo.` | 手动输入、勾选，再关闭。`F5` 搜索刚输入的内容 |
| 联系人 | `Create a contact named Alex and give me editable phone and email fields.` | 在卡片里手填。联系人字段会自动保存，模型目录只看见获准的摘要 |
| 手记与文稿 | `Give me a journal entry for today and a separate editable plain text document.` | 在两个窗口分别输入，在资料库按类型找回 |
| 计算和换算 | `Convert 72 degrees Fahrenheit to Celsius.` 或 `Give me an editable calculator for (25+35)*1.08.` | 前者约 22.22 °C，后者 64.8，可直接改算式 |
| 系统监视 | `Show live guest CPU usage, available memory and uptime on a small card.` | 核对的是 AIOS 来宾，关掉模型后读数继续刷新 |

## 参考和取舍

按 [Mac 附带的 App](https://support.apple.com/zh-cn/guide/mac-help/mchl110b00b7/27/mac/27) 梳理本机能力。参考 [Apple 日历和提醒事项的联动](https://support.apple.com/zh-sg/guide/calendar/icl873b9a527/mac)，同一条提醒可以在日历里完成。参考 [Mac 时钟](https://support.apple.com/zh-hans/guide/mac-help/mchl0c681506/mac) 划分世界时钟、闹钟、秒表和计时器。AIOS 复用自己的对象库、能力授权、Canvas 和窗口，不要求每项功能各自运行一个前端进程。

| 使用场景 | 这一版在来宾内可以完成 | 当前边界 |
| --- | --- | --- |
| 日历 | 定时、全天、跨天事件，重复、按月或按日查看、提前提醒、按时区查询 | 单用户公历，未接共享日历、邀请和账户 |
| 提醒事项 | 无日期、仅日期或定时，重复到期，完成与撤回，日历同源 | 重复项依次完成，无地点触发 |
| 时钟 | 世界时钟、时间换算、一次性或重复闹钟、多个计时器、秒表和分圈 | 到点在顶栏提示，无声音或唤醒硬件 |
| 备忘录与清单 | 本地编辑、追加、勾选、改名、保留条目顺序 | 纯文本，不存 WebView 富文本或脚本 |
| 通讯录 | 姓名、电话、邮箱、单位、地址、生日，按字段更新 | 不拨号、不发信、不访问宿主通讯录 |
| 手记与文本编辑 | 日记日期、正文，纯文稿的替换与追加 | 保存在来宾对象库，未接任意文件路径或附件 |
| 计算器 | 本地解析算式、单位换算、持久算式和实时结果 | 不运行代码。汇率依赖外部数据，未接入 |
| 系统信息与活动监视 | 来宾 CPU 使用率、负载、核数、内存、运行时长、对象卷空间 | 只返回汇总，不列进程、宿主配置或文件 |
| 本机搜索和查看 | 资料库按类别、标题和正文查找，查看快照，重开已有卡片 | 范围为当前用户的系统对象。没有全盘索引 |
| 白板与浏览器 | 继续使用 Living Canvas 和 Orbit，系统服务能与 Orbit 同屏 | 网页、账户、输入和历史继续独立隔离 |

地图、天气、股票、邮件、消息和云同步等依赖外部数据或账户的部分留待以后。照片、音视频、相机、录音、字典、压缩包和通用文件管理需要各自的本地资源、导入机制、编解码或设备权限，本轮没有把它们标为可用。也没有对接 macOS 的系统数据库。

### 需要新资源的本机服务

[个人文件服务](file-service.md)已接入独立用户卷、目录、历史、读写流和回收。[文件夹卡片](learning/53-folder-cards.md)提供本机导航、筛选和多视图操作。[文件系统设计](filesystem.md)后续接入项目检索及 Linux 应用共享。[文件能力设计](filesystem-capabilities.md)单列各层需要的权限。当前文稿和备忘录仍由个人对象服务管理。

以下是接入顺序和验收条件，尚未注册到 MCP。先提供来宾内的文件与附件能力，后续内容服务都可复用对象引用、权限、修订、资料库和删除确认。物理设备和宿主目录默认保持隔离。

| 本机能力 | 数据和业务归属 | 第一条验收路径 |
| --- | --- | --- |
| 文件与预览 | 文件服务持有来宾卷上的内容、类型、大小、父目录和版本。系统选择器给一个范围内的引用。预览进程只有读权限，卡片获得其绑定的文本或预览表面 | 保存文稿，关闭所有视图后从资料库重开。改名不改变引用。替换内容后，旧修订的保存被拒绝 |
| 图片与相册 | 素材库保留原件、相册成员、方向和非破坏性编辑参数。缩略图由单独的解码服务生成 | 同一张图加入两个相册。旋转后恢复原貌。从一个相册移出，另一个相册与原件都还在 |
| 音视频与录音 | 播放服务管理素材、播放位置、音频焦点和输出设备。录音、拍摄需要各自的本机权限和可见的工作指示 | 关闭播放器卡片后能找到原文件和进度。未分配设备的来宾显示设备不可用。仅有播放权限不能启动采集 |
| 词典 | 词典服务管理已安装的离线词库、来源和版本。选中的词条交给查询端口 | 断网查询已安装的词典。没有词库时给出缺失依赖，保留原选区 |
| 归档 | 在文件服务之上，用受限工作目录完成压缩、列目录和按需展开。对解压范围、总大小、重名和中断恢复单独核验 | 只展开选中条目。取消时不改原文件，禁止写出核准目录，覆盖已有内容须核实目标 |

这些服务需要的内容、编解码器、卷和设备各不相同。系统可以为同一对象提供摘要、可编辑字段和完整应用表面。模型仍通过获准的业务动作组合界面，不接收设备句柄、文件描述符或任意路径执行权。

## 一条请求怎么走

```mermaid
flowchart TB
    U["用户"] -->|自然语言| Agent["L5 Agent / IInferenceBackend"]
    Agent -->|发现、读取、请求写入| MCP["进程内 MCP 目录"]
    MCP -->|system.personal / system.local| Adapter["PersonalClient · 本轮引用、修订、权限"]
    MCP -->|system.canvas| Cards["L6 CardsHost · 试绘、命中与提交"]
    U -->|真实键鼠| Native["F4 月历与到期列表 / F5 本机资料 / 删除确认"]
    U -->|真实键鼠| Cards
    Native --> Adapter
    Cards -->|校验后的绑定事件| Adapter
    Adapter -->|system.objects · Unix 域套接字| Core["L4 aios-core / PersonalStore"]
    Core --> Time["民用时间转换、重复与调度"]
    Core --> Stats["计算、来宾采样"]
    Core <--> SQL[("SQLite · 来宾持久对象盘")]
    Time -->|更新队列和去重记录| SQL
    Core -->|事务结果或本地状态| Adapter
    Adapter -->|只投影已绑定属性| Cards
    Cards <-->|像素与受检事件| WPE["每张卡独立的离线 WPE WebView"]
    Adapter -->|本轮别名、授权摘要、回执| Agent
```

1. [会话层](../src/conversation_mcp.cpp)按这一轮的真实白板、上下文和授权生成目录。模型负责理解“把刚才的会改到十点”等指代，选择读取和变更。系统没有中文或英文关键词触发的本地回答。
2. [PersonalClient](../src/personal_client.cpp)用 `object_ref` 映射本轮已有对象和修订。`last_changed_by_agent` 仅标出本会话上次由对象工具修改、至今修订未变的记录。它是线索，不授予权限。关闭模型或清空会话后这条线索失效。
3. [CoreClient](../src/canvas_core.hpp) 经 `system.objects` 到 [Core](../src/core.cpp)。[PersonalStore](../src/personal_store.cpp) 以受信客户端身份确定所有者，在 SQLite 事务内检查修订、字段、类型、时间、容量和动作。旧修订不能覆盖另一个窗口刚保存的值。手输、模型写、到期列表操作共用这里的规则。
4. [CardsHost](../orbit/card_services.cpp) 把业务状态按属性裁剪，交给 [WidgetSDK](../orbit/widget-sdk.hpp) 更新。显示成功、输入收到、数据写入各有回执。卡片内不保存业务真值。日历与提醒指向同一个 `owner / oid / field`，修改后由同一条记录读回。
5. 关闭卡片保留数据和视图定义。关机后按原模式重新启动，已展开视图恢复，已关闭视图保持隐藏。删除数据须在本机单独确认，确认绑定到用户、对象、修订和一次性凭据，有效期 60 秒。模型无确认工具。删除针对整个对象和关联视图，复合对象会列出受影响类型。

## 本机时间与通知

默认 `Asia/Tokyo`。给日程、提醒、闹钟、世界时钟或查询传单独的 IANA 名称。时区来自项目已锁定的 Debian `tzdata 2026f-1` 包，收录 485 个 IANA 名称，构建时生成 [时区表](../src/zone_table.hpp)，来宾不需要网络、进程全局 `TZ` 切换或系统完整时区目录。支持 1971 至 2099 年的安排。可用 [生成器](../tools/cross/zone_data.py) 的 `--check` 核对本机缓存。规则基于编入镜像的时区数据，法规变化后要更新该表。

- `start/end/at` 是源时区的本地时间，格式 `YYYY-MM-DDTHH:MM[:SS]`。跨时区排序和通知使用 UTC。遇到夏令时空缺返回 `nonexistent_time`。遇到同一时间对应两个瞬间，要求 `fold=earlier` 或 `later`。模型需要用户澄清，不得自行改到别的时间。源规则在 [civil_time.hpp](../src/civil_time.hpp)。
- 全天事件的开始日包含、结束日不包含。只给日期的提醒在该日开始进入安静列表。日期类型在另一个时区查看时保留原日期。带时间的事件按查看时区转换。`lead_minutes=-1` 关闭事件通知，0 表示准时，最多提前 10080 分钟。
- [重复规则](../src/schedule.hpp) 支持一次、每天、周一至周五、每周、每月、每年。`until` 包含当天，以原时区为准。每月 31 日跳过没有 31 日的月份。重复遇到当地不存在的时刻时跳过该次。重复提醒按最早未完成项推进，勾选一次只记录一次，撤回恢复最近的一项。下次到期值由 Core 重新计算。
- [调度器](../src/service_agenda.hpp) 由 [Core 主循环](../src/server.cpp) 驱动，无需卡片或模型。通知写入与下一次触发推进同一事务提交。离线期间错过的时刻及新建时已经过去的时刻只入列表。正常运行时，用短暂顶栏提示和数量徽标，不抢焦点。用户可稍后 9 分钟再提醒、忽略本次、完成提醒。忽略与完成是两种操作。
- 倒计时持久化截止时间，暂停时保存剩余毫秒。秒表保存已累计毫秒、最近开始时间和分圈。关闭视图不暂停，重启按当前时间重算，关机时间计入运行中时长。依赖来宾系统时钟，校时可能改变经过时间。系统负载样本用单调时钟。
- 进入 `F4` 后点「日历」，默认看东京今天的日程、定时提醒和已启用闹钟。左右键换日，`Home` 回到今天，`Page Up` 和 `Page Down` 翻页。跨天事件按当天可见的时间段显示。点击「已到期」回到通知列表。两边都是受信系统面板，使用同一条对象记录，能看到本机标签。一次性提醒可完成和撤销完成，重复提醒只允许完成最早未完成项。
- 在到期列表或当天明细里点「月历」，蓝色数字为日程，绿色为未完成的定时或日期提醒，橙色为已启用闹钟。计数超过 99 时界面显示 `99+`，查询仍返回完整数值。高亮表示今天，蓝框表示先前选中的日期。点格子查看当天明细。左右键换月，`Page Up` 和 `Page Down` 换年，`Home` 回到本月。月历和当天明细按东京时间展示，模型查询可用其他时区。


## 模型看到的能力

[目录定义](../src/personal_tools.hpp)和[本次 8 项 JSON Schema 样本](learning/evidence/48-tools.json)供调试，另保留[学习记录 47 的旧目录](learning/evidence/47-tools.json)。样本截于 WA 首次请求，尚无卡片。出现可操作视图后，目录还会按本轮授权加入可用的 `target`。均为进程内 MCP，由系统注册，通过标准工具调用、工具回执和探测到的目录与模型对接。没有新增外部 MCP 进程。

| 服务 | 工具 | 使用方式 |
| --- | --- | --- |
| system.local | `system_clock` | 用 `zone`、可选 `at` 和最多 32 个 `zones` 比较同一时刻。返回星期、月天数和月初星期 |
| system.local | `system_agenda` | `mode=calendar` 查询指定时区 1 至 42 天内出现或跨入的事件、提醒和已启用闹钟。`mode=busy` 仅合并日历事件的占用时段。`mode=due` 查到期列表，不传日期。分页用 `next_offset`。`mode=month` 传该月任意日期，省略 `days`、`offset`，只返回日期和每天的数量 |
| system.local | `system_calculate` | 必填 `expression`。换算同时传 `from` 和 `to`。本地解析四则、括号、乘方、百分号、开根、三角、对数和舍入等。支持长度、面积、质量、体积、时间、温度、速度、数据量、能量、压强、角度，共 60 种单位 |
| system.local | `system_device` | 无参数。CPU 为来宾两次采样的忙碌占比，数据不足时缺省。`load_1m` 是平均负载。分开显示物理内存和对象盘空间 |
| system.personal | `system_objects_list` | 按 `kind`、对象标题子串 `query`、`offset` 查，包括无视图和已关闭的对象。也可按当前可见卡片 `target` 单独查 |
| system.personal | `system_object_apply` | `create`、`add`、`request_delete`、下表 29 个动作。存在卡片渲染器时可用 `open` 恢复已有视图。一次只提交一个业务动作 |
| system.canvas | `canvas_web_apply` | 可在创建时同时声明新业务数据和视图。载入已有数据时使用 `object_ref`。修改界面不改业务字段。卡片操作见 [HTML 说明](html-cards.md) |

查整月分布时，`system_agenda` 的 `month` 模式一次读取完整月份。例子 `{"mode":"month","date":"2030-01-16","zone":"America/New_York"}` 返回月首 `date`、月首星期 `weekday`（周一为 1）、当地今天 `today` 和逐日数组 `days`。每项有 `day`、`events`、`pending`、`alarms`，没有名称、正文或对象引用。跨日事件每天计一次，恰好在午夜结束时不计入下一天。查询整月不会把月初当作后续追问的“那天”。

询问“明天下午有空吗”时，模型可用 `system_clock` 获得本地日期，再用 `system_agenda` 的 `busy` 模式请求日程占用。结果有本地时间与 UTC 时间，不含名称、对象标识或操作引用。按左闭右开区间裁切、合并，首尾相接视为连续占用。跨时区全天事件按查看地的日界计算。提醒和闹钟不自动占用时间。读完所有页后，模型根据用户对工作时段等要求推算可选空档。

刚存了日程、还没有出卡片时，可以追问“那天上午九点到十二点我有哪些空档”。模型在 `system_agenda` 中显式选择 `date="recent"`。本机保存[短期日期引用](../src/agenda_reference.hpp)，从一次性日程、提醒或闹钟的当前修订解析日期。给出其他时区时，定时项按开始时刻换日，全天项保留日期。成功查询某个明确日期也可成为下一次追问的依据，该日期不代表特定时刻。每条日期引用最多保留到接下来的第 3 轮、30 分钟，先到者为准。关闭模型、清空会话或撤销上下文共享会丢弃引用。重复规则、多项安排、过期引用没有唯一日期，返回 `no_recent_day`。已被修改或删除的对象返回 `stale_recent_day`，此时需要重新查找或向用户澄清。见[两轮实测](learning/47-local-services.md#没有卡片时那天指哪一天)。

### 业务动作

每个对象支持多个字段，主键由用户、对象、字段 ID 组成。`kind` 决定数据结构和可用动作，`field` 是字段 ID。可以把同一张卡里的计时器和清单存成同一对象的不同字段。单个对象最多 64 个字段，包括最多 4 个备忘录。单个正文上限 4096 UTF-8 字节，常规单行标签上限 512 字节。对象完整投影、卡片定义和消息另有总量限制。创建仅含一个日程、提醒或闹钟的对象时，省略 `label` 会沿用对象标题。显式留空会保留空值。之后修改卡片标题不改变该字段。

| 字段类型 | 动作 | 数据含义 |
| --- | --- | --- |
| `event` | `event.update` | 修改标题、起止、时区、提前量或整条重复规则 |
| `reminder` | `reminder.update`、`reminder.set` | 前者改定义，后者传布尔值完成或撤回 |
| `alarm` | `alarm.update`、`alarm.set` | 改闹钟规则，单独启停 |
| `timer` | `timer.set`、`timer.start`、`timer.pause`、`timer.reset` | 设置 1 至 86400 秒，设置时开始计时 |
| `stopwatch` | `stopwatch.start`、`stopwatch.pause`、`stopwatch.lap`、`stopwatch.reset` | 区分未开始、计时中、已暂停，累计计时和最多 32 条分圈记录，卡片显示按秒刷新。Core 从已存分圈计算 `stopwatch.lap_count`，界面只绑定圈数时不会收到完整明细。单圈取 `stopwatch.lap_durations_ms`，经过每个分圈点的累计用时取 `stopwatch.laps_ms` |
| `memo`、`check` | `memo.set`、`memo.append`、`check.set`、`check.rename` | 替换或追加备忘，勾选或改名。业务顺序独立于 CSS 排列 |
| `contact` | `contact.update` | 只替换显式提供的字段 |
| `journal`、`document` | `journal.set`、`journal.append`、`document.set`、`document.append` | 分别修改日记和普通文稿的正文 |
| `calculator` | `calculator.set`、`calculator.press` | 保存表达式或输入一个合法键。Core 实时推导结果，保留按等号后的输入状态。单次换算用 `system_calculate` |
| `counter` | `counter.increment`、`counter.decrement`、`counter.reset` | 加一、减一、还原初值 |
| 到期记录 | `notice.dismiss`、`notice.snooze` | 用原始 `fire_ms` 精确操作一条通知，不改变重复规则 |

[类型表](../src/service_types.hpp)、[字段验证](../src/personal_data.hpp)、[持久化实现](../src/service_records.hpp)和[前端可绑定端口](../src/service_bindings.hpp)分别定义类型、合法输入、数据读写与 UI 表达。`system_object_apply` 的 `value` 是类型化参数。比如改期使用 `{"action":"event.update","object_ref":"o7_1","field":"review","value":{"start":"2030-01-16T10:00","end":"2030-01-16T10:30"}}`。示例别名只在对应请求有效。

### 哪些属性能直接绑定到控件

以下是[系统记录绑定表](../src/service_bindings.hpp)里的 41 个可读属性，其中 13 个也支持直接输入。表里省略了同一行反复出现的类型前缀。例如 `contact` 行的 `phone` 对应 `data-bind="contact.phone"`。`data-target` 指向这一条记录里的字段 ID，输入控件还需要自己唯一的 `id`。可编辑属性也能用普通文字只读展示。

| 类型前缀 | 文本输入或复选框可写 | 仅供该卡片读取 |
| --- | --- | --- |
| `event` | `label` | `start`、`end`、`zone`、`repeat`、`until`、`all_day`、`lead_minutes` |
| `reminder` | `label`、`done` | `at`、`zone`、`repeat`、`until`、`all_day`、`overdue`、`completed_through` |
| `alarm` | `label`、`enabled` | `at`、`zone`、`repeat`、`until` |
| `stopwatch` | 用下方的动作按钮 | `elapsed_ms`、`running`、`state`、`lap_count`、`laps_ms`、`lap_durations_ms` |
| `contact` | `name`、`phone`、`email`、`organization`、`address` | `birthday` |
| `journal` | `body` | `date` |
| `document` | `body` | 无 |
| `calculator` | `expression` | `result`、`error` |

`reminder.done` 和 `alarm.enabled` 使用复选框，其余 11 个编辑入口使用文本输入。秒表的 `start`、`pause`、`lap`、`reset` 是动作，按钮使用 `data-action="stopwatch.lap"` 等完整名称。例如数字读数绑定 `stopwatch.elapsed_ms` 时显示时分秒，分圈列表保留毫秒。倒计时、计数器、备忘录、清单、时区和设备读数见 [HTML 绑定说明](html-cards.md#允许的表达与交互)。

以联系人为例，下面两个控件分别编辑电话、显示生日。电话输入事件只能生成这一个属性的 `contact.update`。生日要经独立的业务请求修改。卡片拿不到没有绑定的邮箱或住址。

```html
<input id="phone_editor" data-bind="contact.phone" data-target="person">
<time data-bind="contact.birthday" data-target="person"></time>
```

[WebView 解析器](../orbit/widget-markup.hpp) 收集读取和编辑目标，[受信宿主](../src/web_card.hpp) 核对类型与路由。[事件处理](../orbit/card_services.cpp) 校验当前焦点、真实输入、修订和字段范围。只读属性不能靠把 `span` 换成 `input` 获得写权限。可通过 `event.update` 等获准的系统业务操作改期，Core 会重算通知，再把新时间投影到所有相关显示位置。

### 创建、更新和关闭

- 只保存时用 `system_object_apply` 的 `create`。有渲染器时，明确要求无界面可传 `background_only=true`。附加业务字段用 `add`。不需要先打开或构造 WebView。
- 同时要求新数据和卡片时，优先在同一条 `canvas_web_apply` 的 `create` 里提供 `data`、HTML、CSS 和尺寸。L6 等待试绘与绑定校验后，由 L4 批量落盘。L6 将保存的业务状态投影到控件，再核对新版本的测量和实际画面。已落盘后若无法核验，返回 `projection_unconfirmed`，保留数据。如果先执行了保存，完成后只能在原有权限内为新对象附加一张视图，不能第二次写入，也不能切换到其他对象。画面未核实时单独报告数据保存结果。只完成数据写入不会算作显示成功。
- 先读过记录再创建视图时，要选 `object_ref` 和真实绑定。另建业务对象显式提供 `data`，独立说明图声明 `unbound=true`。系统从不通过自然语言标题匹配记录。已有卡片可以用 `patch` 重新排版，保持字段 ID。一次只允许一张活动视图绑定同一对象。
- 业务字段校验失败一次也没写入时，系统把错误码和出错位置返回模型。只允许修正指定值，锁定原目标、顺序和其他字段。时区歧义应澄清。过期修订、撤权、提交结果未知都不能盲重试。对已有视图的用户输入，按真实设备事件排序，等对应 WebView 处理完点击后再交付键盘事件，避免焦点切换时吞掉首字符。
- 同批混入一次查阅和一次写操作时，支持拆分的组合在派发前整批拒绝。收到 `mixed_read_write` 后，只能单独重提原函数及原参数。系统比较解码后的参数，改动目标或内容会收到 `scope_changed`。需要根据查询结果决定参数时，先读完再单独写。
- 关掉 View 不清除 Object。`F5` 里可看本地资料、搜索、恢复已经保存过的视图。只有对象而没有卡片定义时，可以直接查看本机记录，或让 AI 为它设计视图。`F4` 处理到期通知。资料库的删除和模型申请删除都要求同一个本机确认流程。

### 一个已保存日程的示例视图

以下是模型可以提交的操作示意。`review` 属于已有日程，`object_ref` 必须来自当前轮。时间、标题由 Core 提供。模型决定布局和视觉。改期后可重新投影时间，时钟无需每秒推理。

```json
{
  "ops": [{
    "op": "create",
    "object_ref": "o7_1",
    "title": "评审日程",
    "viewportVU": {"w": 38, "h": 20},
    "resizable": true,
    "html": "<section><b data-target='review' data-bind='event.label'></b><time data-target='review' data-bind='event.start' data-format='date'></time><div><time data-target='review' data-bind='event.start' data-format='hm'></time> — <time data-target='review' data-bind='event.end' data-format='hm'></time></div><footer>纽约现在 <time data-bind='clock' data-zone='America/New_York'></time></footer></section>",
    "css": "section{min-height:100vh;padding:14px;background:#eff6fb;color:#103447}b{display:block;font-size:19px}div{font-size:24px;margin:8px 0}footer{color:#116159}"
  }]
}
```

提醒控件可绑定 `<input id="toggle" type="checkbox" data-target="todo" data-bind="reminder.done">`。同一表面引用 `todo` 的文字可用 `<span data-target="todo" data-bind="reminder.label"></span>`。绑定只是声明。L6 复核编译后的属性和事件路由，L4 再核验真实目标与当前修订。普通 HTML 无数据库、网络、用户任意脚本或文件权限。

纯动态视图可以只放一个 `<time data-target="review" data-bind="event.start"></time>`。系统先在空的文字位置临时测量一个字形，移除后才允许首帧绘制，不提前把业务内容发给未核验的卡片。只有绑定、落盘、真实值所在的新画面均已核验，才报告完整显示。隐藏或全透明的唯一控件仍然通不过试绘。状态标签见[声明式卡片](html-cards.md)。

## 持久化与可见范围

- [SQLite 迁移](../src/service_schema.hpp) 维护 `user_version=4`，自动升级旧对象盘。旧视图只在升级时减去 3 VU 标题栏，保留原内容高度。`preferences` 保存各所有者的系统开关和修订，`calculator_totals` 保存等号后的状态。`objects` 管身份和修订，`properties` 管备忘、清单、计时器与计数器，`views` 保存视图定义和布局，`field_index` 是跨表类型索引视图。`schedules`、`completed_reminders`、`contacts`、`entries`、`watches`、`laps` 由各业务类型持有。`pending` 管下次触发，`notices` 管已到期记录。升级后不要用旧程序写回新版数据库。
- F5 本机搜索可以检查正文、联系人和标签。模型查询只支持对象标题和类型等筛选。对象标题、字段 ID、日程时刻与状态、勾选、秒表分圈、计时和计数等可在获准查询中共享。手输正文、联系人字段、标签、算式、数据库键和确认票据不随工具摘要发送。不要把私有内容填入标题或字段 ID。直接在提问中写的姓名、单位、电话或正文等会随该次提问发送。
- 默认 MCP 入口先用 [ContactInputs](../src/contact_inputs.hpp) 识别单独的常见 ASCII 邮箱，如 `sample+lab@example.test`。在写入历史和发送推理请求前换成 `emailRef…`。只有 `contact` 的 `value.email` 可在来宾的执行副本里解析本轮引用，含新卡片的 `data`。过期引用被拒绝，没有提供网站时不开放主页导航。带协议、账号密码、路径的 URL 仍由 Orbit 校验。这里没有通用脱敏功能，粘贴复杂地址或敏感文稿前仍要检查内容。
- 卡片只收到其绑定的属性，`device.*` 只投影系统汇总。卡片定义和手输值分开。跨进程输入、重启恢复、移除和布局不会触发导航或重复业务提交。遇到局部连接中断，其他卡片仍各自接收数据。断开的视图重连后按当前权限从 Core 重新读取。恢复一组卡片的访问权限时，全部读回成功后才重新公开对应的本机投影。
- 调试见[学习记录 47](learning/47-local-services.md)。Windows 使用原生双架构 QEMU 的临时盘，Mac UTM、Windows 日常对象盘和真实用户资料都不在自动测试范围。
