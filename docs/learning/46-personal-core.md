# 46　关掉所有卡片后，谁还在管理数据

2026-12-26，Windows 原生 QEMU，v0.0.7 开发镜像。把 [个人对象服务](../system-objects.md) 从 Web 卡片构建中拆出，基础版和 Orbit 都链接同一套 Core 服务。以下实验分别验证谁在写数据、谁在计时、改外观会不会改内容。测试使用独立临时盘，不读取日常机的对象。

## 先关窗，改清单，最后断开模型

在 x86-64 WA 临时机 `bf73f5956eb1`，以空白 Orbit 启动，用已授权的 DeepSeek Flash 高推理模式。只向来宾输入自然语言，未预置测试卡片、工具调用或 HTML。

| 输入 | 观察到的结果 |
| --- | --- |
| 帮我做个浅蓝色的周末出行清单，每一项都可以直接编辑文字和勾选并自动保存，三项依次是雨伞、车票、相机。 | 创建一张可编辑清单，数据版本 1，视图版本 1 |
| 关闭周末出行清单，保留数据。 | Web 卡片列表为空，关闭只提交一次 |
| 先别打开窗口，直接把刚才保存的周末出行清单第二项改为“高铁票和身份证”，保留其他项。 | 调用了两次工具，`object_result=committed`，没有新建卡片 |
| 在本机执行 `ai off`，核对 `cloud=off key=missing`，再按 `F3` | 还原后依次显示雨伞、高铁票和身份证、相机 |

| 刚创建 | 关窗后已提交修改 | 断开云端后按 F3 |
| --- | --- | --- |
| [![浅蓝色清单，第二项是车票](evidence/46-list-start.png)](evidence/46-list-start.png) | [![白板只剩空白 Orbit](evidence/46-list-hidden.png)](evidence/46-list-hidden.png) | [![重新显示的清单，第二项是高铁票和身份证](evidence/46-list-reopened.png)](evidence/46-list-reopened.png) |

关窗后修改走 `system_objects_list → system_object_apply → PersonalClient → system.objects → PersonalStore`。模型按本轮对象引用及字段顺序选择目标。`check_order` 代表清单原有顺序，JSON 对象的键排序不参与定位。清单正文和手输的条目文字不随查询返回。重新打开时，由系统把保存的值送到绑定相同字段的控件。

## 换外观和改正文分别计数

用同一镜像另起一台临时机。备忘录和计时器分属两个对象。记录下来的读数是各轮结束时的计时器状态，和取屏时刻可能相差一秒。

| 自然语言输入 | 备忘录数据版本 | 视图版本 | 倒计时 |
| --- | --- | --- | --- |
| `show a soft mint editable memo titled Packing with the first line bring a hat and a separate navy five minute countdown with a live progress ring` | 1 | 1 | 04:59 |
| `append sunscreen to my Packing memo on a new line` | 2 | 1 | 04:53 |
| `give my Packing memo a pale yellow background and a purple border without changing my text` | 2 | 2 | 04:49 |
| `close the Packing memo` | 保留 | 无活动视图 | 04:43 |
| `reopen my saved Packing memo` | 2 | 新实例第 1 版 | 04:37 |

| 刚创建 | 追加、换肤、关闭、重开后 |
| --- | --- |
| [![薄荷色备忘录和五分钟计时器](evidence/46-memo-start.png)](evidence/46-memo-start.png) | [![淡黄紫边的卡片保留两行文字，计时器仍在走](evidence/46-memo-restored.png)](evidence/46-memo-restored.png) |

最后一轮云端收尾出现一次 `tool_markup`，控制器恢复后 `resumed=1`、`last_outcome=done`、`last_commits=1`。重开只执行了一次。两组测试共八次自然语言请求，每次对应一次提交，均未发生写操作拦截。每组结束前都核对过 `cloud=off key=missing` 并正常关机。

## 从没有界面的对象开始

在 Windows ARM64 WA 临时机 `7bfaa82218db` 上用真实 DeepSeek Flash 做反向验证。通过调试入口比对本机对象键，测试记录和截图均不包含该键。

| 步骤 | 结果 |
| --- | --- |
| 帮我开始一个叫“阅读”的十五分钟倒计时。只在后台计时，先不要在白板上显示。 | 一次业务提交，数据库一条记录，`cards=[]` |
| 把刚才在后台走的“阅读”倒计时显示到白板上，深蓝色，带实时进度环和暂停、继续按钮。保留原来的剩余时间。 | 两次工具调用，核实一个 HTML 视图。原记录仍在，读数为 14:37 |
| 收起阅读计时器的卡片，保持后台计时。 | 关闭视图后 `cards=[]`，记录仍只有原来一条 |
| `ai off` 后核对 `cloud=off key=missing`，按 `F3` | 恢复时系统读数 14:29，随后截屏为 14:28。计时器仍在运行 |

| 后台计时 | 第一次显示 | 离线恢复 |
| --- | --- | --- |
| [![白板未创建倒计时窗口](evidence/46-reading-background.png)](evidence/46-reading-background.png) | [![阅读计时器和进度环，读数 14:37](evidence/46-reading-displayed.png)](evidence/46-reading-displayed.png) | [![云端关闭，读数 14:28](evidence/46-reading-offline.png)](evidence/46-reading-offline.png) |

三轮各自只有一次提交，没有重试写入。对象数据版本始终为 1，计时秒数根据同一个截止时间计算。测试结束再次核对密钥已清除，临时机正常关机。

## 不带 WebKit 的验证

在 Windows 运行 `.\AIOS.cmd run --base --terminal`，在来宾第一串口执行下列命令。用新建时返回的对象键替换 `KEY`。日常机输入这些命令会真的新增记录，自动回归使用临时盘。

```text
objects create timer 600
objects info KEY
objects open KEY
objects timer.pause KEY
objects info KEY
objects timer.start KEY
```

基础镜像没有 WebView，`open` 返回 `no_renderer`，倒计时仍能查询和暂停。运行时保存截止时间，暂停时保存剩余毫秒。关机期间没有执行定时任务，启动后系统按时钟重新计算。这个实验不验证到点通知或唤醒。

| 检查入口 | 直接检查的事实 |
| --- | --- |
| [基础版启动回归](../../tools/cross/smoke.py) | 无模型、无 WebKit，拒绝零秒，新建 600 秒倒计时，正常关机，同盘再启动后余量减少，暂停后不再变化 |
| [基础版模拟 HTTPS](../../tools/cross/personal_test.py) | 无渲染器创建复合记录，追加计数器、暂停计时器、追加正文，最终只有一个对象且数据版本为 4。核对条目顺序、回执与正文隔离 |
| [双架构服务和协议断言](../../tools/cross/surface_test.py) | 旧数据库迁移、原子事务、绑定类型、过期修订、单次删除凭据、模型工具的实际参数和撤权 |
| [有 WebKit 的模拟 HTTPS](../../tools/cross/system_objects_test.py) | 真实键鼠、刚输入就关闭、换肤、关闭后写入、断云、重启、恢复、删除取消和确认。错误绑定和错误关闭参数须返回可修正的原因 |
| [旧版进度迁移](../../tools/cross/legacy_objects_test.py) | 用原有 AIO1 格式生成两份合成记录。分别打开旧式节点卡片和 HTML 卡片，保留勾选，暂停计时并增加计数。第二次使用普通镜像核对数据版本、暂停余量和内容像素，确认删除后旧副本不能再导入 |
| [实际导出的四份工具定义](evidence/46-tools.json) | 从临时来宾发给模拟服务的 `tools` 中摘出界面和对象工具。窗口引用只在该轮测试有效 |

在最终 x86-64 WA 镜像 `862fd0df73e9` 上，模拟服务测试中运行的计时器在关闭并重启后从 593 秒降到 573 秒，另一个已暂停的计时器保持 881 秒。连续输入四个字符后立即关闭，按 `F3` 重开时数据版本增加 4，手输的清单文字仍在。单独确认删除只移除选中记录。

## 这次定位到的问题

- 早期界面把控件声明当成业务初值，服务只随 Web 卡片构建。现在 [C++ 类型定义](../../src/personal_data.hpp)和 [SQLite 事务](../../src/personal_store.cpp)都在 Core。单独新建记录可完全不提供界面。一次申请新建数据和界面时，`data` 由系统校验，试绘时只核对绑定类型和字段，试绘通过后整批提交。修改视图不能隐式加字段。
- 兼容的 `elements` 格式曾强制要求控件重复写清单文字和计时秒数。现在普通视图只引用类型和字段 ID，`inspect` 不会得到旧式控件的重复初值。若用 `changes` 直接改动这些业务字段，返回 `object_field_change`。
- 早期一次实测已找对清单，关闭时却收到 `stale_revision`。诊断不保存原始工具参数，这条错误码不足以还原模型当时传入的版本。现在只剩 Web 卡片时也会公开 `canvas_dismiss`。使用 `canvas_web_apply` 关闭只需要 `op` 和 `target`，系统核对本轮快照与实际视图。传了格式错误的版本会得到 `invalid_close_revision`，视图确实已变仍返回 `stale_revision`。编辑和布局继续要求当前版本。
- 一个关机回归发现对象盘切为只读时返回 `Resource busy`。Core 在通知 init 前先关闭 SQLite，启动和关机回归都检查 `AIOS: object volume read-only`，避免只看到虚拟机退出便判断写盘结束。
- 一次 ARM64 WB 测试在勾选清单后立刻比较倒计时的像素，两个样本相同。这种采样无法区分两次读数落在同一秒、状态没有前进或界面没有重绘。现在[测试](../../tools/cross/web_cards_test.py)分别检查系统余量下降与 WPE 重绘，再确认暂停期间两者都不变。

## 最终镜像回归

| Windows 原生 QEMU | x86-64 | ARM64 |
| --- | --- | --- |
| 基础镜像，离线与模拟推理 | `a94ad6f424bf` 通过 | `e82358d61277` 通过 |
| Orbit 镜像，旧进度导入、A/B/C 离线浏览、WA/WB 工具与交互 | `862fd0df73e9` 通过 | `7bfaa82218db` 通过 |
| WA 跨重启，运行中的余量和暂停余量 | 593 → 574 秒，暂停 881 秒 | 593 → 570 秒，暂停 880 秒 |
| WB 跨重启，运行中的余量和暂停余量 | 593 → 573 秒，暂停 881 秒 | 593 → 570 秒，暂停 881 秒 |
| 独立十卡测试，单卡脚本阻塞 12 秒 | 其他卡片 36/36 次标记变化 | 其他卡片 36/36 次标记变化 |

余量表取自同一次 `test-mcp all` 的系统对象重启测试。各轮耗时会有差异。四组都核对了快速输入后关闭再恢复、删除取消、确认后只删除目标对象。x86-64 的通用 MCP 测试先用较早镜像完成，兼容格式精简后另用 `mcp_test.py x86_64 --mode all` 在最终镜像上重跑通过。ARM64 的自主浏览器曾在等待受控站点画面时超时，最终镜像重跑通过，单次失败的诱因未确定。

## Windows 复现

```powershell
.\AIOS.cmd build all
.\AIOS.cmd orbit-build all
.\AIOS.cmd test all
.\AIOS.cmd test-objects all
# 以下是更大范围的回归，test-mcp 也覆盖 WA 和 WB 的系统对象交互
.\AIOS.cmd test-cards all
.\AIOS.cmd test-mcp all
.\AIOS.cmd orbit-test all
```

以上命令不需要真实推理密钥。日常排查只跑 `.\AIOS.cmd test-objects x86_64 --mode WA` 即可覆盖单架构的独立系统服务、旧版存档和 WA 重启路径。真实模型测试分别覆盖 Windows 的 x86-64 WA 清单与备忘录、ARM64 WA 后台倒计时。x86-64 的真实模型截图采于兼容格式精简前，之后两种架构都重建了镜像，并分别验证旧存档迁移。Mac UTM 未实测，各架构和模式的日常数据盘保持独立。
