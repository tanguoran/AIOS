# 45　换掉卡片后，同一份数据怎么继续用

> 本文保留当时的试验和 `initial` 参数。当前接口已改为显式 `data` 数组，基础版也有系统服务。参见[第 46 篇](46-personal-core.md)和[当前工具定义](evidence/46-tools.json)。

2026-12-26，Windows 原生 QEMU。使用带 Orbit 的开发镜像、独立测试盘和临时来宾。对象和授权契约见[个人对象服务](../system-objects.md)，界面语法见 [HTML 卡片](../html-cards.md)。[四个工具的实际 JSON Schema](evidence/45-tools.json)摘自模拟服务收到的 `tools`，里面的窗口引用只对当轮合成白板有效。

## 可见结果

| 新建 | 追加正文、换肤、关闭后重开 |
| --- | --- |
| [![薄荷色 Packing 备忘录与五分钟计时器](evidence/45-created.png)](evidence/45-created.png) | [![原备忘录换肤后恢复，计时器继续走](evidence/45-restored.png)](evidence/45-restored.png) |

在 x86-64 WA、1600 × 900 的空白临时机启用已授权的 DeepSeek。只输入下面五句自然语言。截图对应镜像 `93c00e7c99d4`，不含用户日常对象。终端核对了 `cloud=off key=missing`，再关机。

| 用户输入 | 实测 |
| --- | --- |
| `show a soft mint editable memo titled Packing with the first line bring a hat and a separate navy five minute countdown with a live progress ring` | 一次提交两个独立视图。备忘录和计时器各有一条数据记录，起始读数 04:59 |
| `append sunscreen to my Packing memo on a new line` | 查询后追加一次，数据修订 1 → 2，视图修订仍为 1 |
| `give my Packing memo a pale yellow background and a purple border without changing my text` | 视图修订 1 → 2，数据修订仍为 2。模型收尾出现 `tool_markup`，只重写文字，未重复执行 |
| `close the Packing memo` | 原窗口退出，计时器仍显示 |
| `reopen my saved Packing memo` | 新视图代次 2，保留两行正文、黄色背景和紫色边框。计时器 04:41，未重置 |

早先实测暴露了编辑器属性被拒、把数据写进标记、图形大于视口等问题。现在允许经过限制的编辑器属性，宿主关闭自动填充与拼写检查。正文放在独立 `initial` 中。试绘对过大的动态 SVG 返回 `invalid_graphic_bounds` 和两组实际尺寸。测试向 272 × 192 的视口提交 180 × 600 的图形，整批未安装，修正为能放下的图形后才提交。前两次试验中出现过模拟键入未完成和模型输出未通过校验，未用预写界面充当模型结果。

## 中文清单的局部修改

| 初次生成 | 修改第二项、关闭、按 F3 恢复 |
| --- | --- |
| [![雨伞、车票、相机](evidence/45-list.png)](evidence/45-list.png) | [![第二项改为车票和证件](evidence/45-list-reopened.png)](evidence/45-list-reopened.png) |

另开一台 x86-64 WA 临时机，镜像 `ace547db7b42`。向真实 DeepSeek 依次输入以下三句。

1. 帮我做个浅蓝色的周末出行清单，每一项都可以直接编辑文字和勾选并自动保存，三项依次是雨伞、车票、相机。
2. 把清单的第二项改成“车票和证件”，界面布局和其他项保持不变。
3. 关掉这份清单，内容保留。

第二轮数据修订从 1 变为 2，界面修订仍为 1。第三轮关闭后按 F3 重开，只有第二项文字变化，其他两项和布局都保留。验收后关闭推理并核对 `cloud=off key=missing`。这轮是在可见视图上修改，后续独立的数据库测试还覆盖清单隐藏和视图换序。

## 清单关闭期间修改，离线恢复

| 最初的三项 | 修改时没有清单窗口 | 关闭推理后按 F3 |
| --- | --- | --- |
| [![初始清单](evidence/45-hidden-created.png)](evidence/45-hidden-created.png) | [![修改后白板只有 Orbit](evidence/45-hidden-changed.png)](evidence/45-hidden-changed.png) | [![离线打开，第二项已经更新](evidence/45-hidden-offline.png)](evidence/45-hidden-offline.png) |

在包含清单顺序的 `a0c90a6fac6e` 镜像又做了一次 x86-64 WA 真实 DeepSeek 测试。按上面第一句创建，同一轮中 `invalid_svg` 和 `invalid_attribute` 各出现一次，模型两轮修正后成功，整批只有一次提交。随后输入“关闭周末出行清单，保留数据。”，串口确认 `cards=[]`。再输入下句。

> 先别打开窗口，直接把刚才保存的周末出行清单第二项改为“高铁票和身份证”，保留其他项。

收到 `action=system_object`、`mcp_calls=2`、`last_commits=1`、`object_result=committed`，清单仍未打开。执行 `ai off`，确认 `cloud=off key=missing` 后才按 F3。截图右上显示“云端关闭”。第二项变为“高铁票和身份证”，雨伞和相机仍在原位。新实例的业务修订为 2。结束前再次核对无密钥并正常关机。

## 真实键鼠和本机状态

| 写入备忘录与清单 | 申请删除，等待单独确认 | 不注入模型，重启后恢复 |
| --- | --- | --- |
| [![合成的本机输入](evidence/45-typed.png)](evidence/45-typed.png) | [![本机删除弹窗](evidence/45-confirm.png)](evidence/45-confirm.png) | [![原视图、暂停与运行中的计时器](evidence/45-reboot.png)](evidence/45-reboot.png) |

这组三图来自 x86-64 WA 镜像 `a5c55b77c333` 的自动回归，模型为本机模拟服务，渲染、键鼠、Core 和对象盘均在实际来宾内。输入是故意设置的测试标记。接收端逐次检查模型请求，拒绝泄漏手输正文、条目文字、普通草稿、确认凭据或数据库路径。重启前后比较正文和条目所在区域的像素，并核对勾选数与修订，避免只看保存提示。

- **隐藏条目**　初次创建时按 `a`、`Extra` 的顺序存入清单。新界面只显示 `a`，回执仍有完整的 `state.check_order`，界面的 `view_check_order` 只列 `a`。关窗后按业务顺序勾选第二项，`view_open=false` 且 `projection_sent=false`。重开后模型读到两个勾选状态，界面只画第一个。申请删除整份对象时，系统确认框列出 1 份备忘录和 2 项清单。
- **冷启动**　先创建一张记录卡和一个 15 分钟计时器，暂停计时。再通过没有 UI 的 `create` 启动 600 秒后台计时，挂上声明 900 秒的界面。系统继续按原 600 秒运行。关闭后正常关机，重启时只恢复前两张。按 F3 打开后台计时器。截图这次从 595 秒走到 572 秒，暂停项始终为 882 秒。其他轮次按实际启动用时变化。
- **快速关闭**　把光标放在输入框并把鼠标移到外框关闭区域。快速输入四个字符，12 毫秒后点击关闭。在加入输入处理回执前，x86-64 连续三轮只提交一个字符。旧逻辑过早撤掉了焦点。现在 SDK 在 WebKit 默认动作完成后发出 `input_done`，宿主在已经派发的输入处理完后释放视图。超时保留窗口并提示核实。测试重开后要求修订增加 4，并核对另一个字段仍然存在。
- **修复和重放**　把 600 秒错误编码为字符串，Core 返回 `invalid_seconds`。同一调用范围可修成整数，最终只提交一次。再次刻意把修正请求改投另一个计时器，返回 `scope_changed`，提交次数为零。过期对象引用、失效授权、错误类型、存储结果未知和删除都不能通过这条路径获得新权限。正文与条目内容不做自动截断改写。
- **删除**　模型只得到 `awaiting_confirmation`。Enter 无效，Esc 取消，数据仍在。重启后通过本机串口申请确认，用 QEMU 鼠标点击系统界面红色按钮。重新列出对象，核对少且只少指定对象，旧键不能重新打开。Core 契约另测确认超时、修订变动、跨 UID、重复使用及旧进度副本退役。

## 从输入跟到数据库

1. Windows 开发镜像使用 [Linux 6.18 系列](33-windows-cross.md)。按键从 `drivers/input/evdev.c` 的 `evdev_read` 到 [display.cpp](../../src/display.cpp)，再经 [事件循环](../../src/protocol_main.cpp) 和 [CardsHost](../../orbit/cards-host.hpp) 交给当前 Surface。`cards-runtime` 将它投给对应 WPE WebView。
2. [WidgetSDK](../../orbit/widget-sdk.hpp)把真输入变为字段操作。以备忘录为例，`memo.set` 带字段 ID、序号与新正文返回。宿主核对当前实例和编辑权限，补入本地对象键与修订。`input_done` 只负责输入顺序，没有业务写权限。
3. [CoreClient](../../src/canvas_core.hpp)通过 `AF_UNIX / SOCK_STREAM` 调用 `system.objects`。Linux 对应 `net/unix/af_unix.c` 的 `unix_stream_sendmsg`。[server.cpp](../../src/server.cpp)校验对端身份，Core 检查调用者后进入 [PersonalStore](../../src/personal_store.cpp)。
4. SQLite 使用参数化语句和事务。[对象盘](../../tools/cross/image.py)格式为 ext4。同步写入可沿 `fs/sync.c` 的 `vfs_fsync_range`、`fs/ext4/fsync.c` 的 `ext4_sync_file` 和 `drivers/block/virtio_blk.c` 的 `virtblk_queue_rq` 排查。这里列的是源码入口，没有对每次写入做内核跟踪或物理断电实验。
5. 成功回执含新状态，本机将它投给已绑定的界面。模型只拿操作结果和授权的摘要。`projection_sent` 表示已发出状态，`web_display=verified` 表示视图提交有匹配显示帧，`object_result=committed` 表示系统操作确认。三者需要分别检查。

## 最终开发镜像的离线回归

以下为 `system_objects_test.py` 在 Windows 原生 QEMU 的实测读数。起止值按整秒向上取整，期间包括关闭卡片、关机、启动、重开。两种计时器的预期不同，运行中的那只计入中间经过的时间，暂停的那只必须与重启前相等。

| 架构与镜像摘要前缀 | 模式 | 运行中，秒 | 暂停，秒 |
| --- | --- | --- | --- |
| x86-64 `a5c55b77c333` | WA | 595 → 572 | 882 → 882 |
| x86-64 `a5c55b77c333` | WB | 594 → 573 | 881 → 881 |
| ARM64 `748cd39e5c20` | WA | 594 → 570 | 879 → 879 |
| ARM64 `748cd39e5c20` | WB | 594 → 573 | 881 → 881 |

四组均通过隐藏条目、快速输入、拒绝跨目标重试、独立删除确认和离线恢复。`html_cards_test.py` 在这四组镜像配置均验证了失败定位、整批回滚与恢复。旧版 `web_cards_test.py` 另在两种架构的 WA 验证十卡操作与重启。上面的真实模型截图保留了各自对应的镜像摘要。

## 复现

在项目根目录用 Windows PowerShell 运行。下列命令不读取真实 API 密钥。

```powershell
.\AIOS.cmd orbit-build all
.\AIOS.cmd test-cards all
.\AIOS.cmd test-mcp all
```

只复查个人对象或 HTML 绑定时可使用内置 Python。`--mode` 可以选 `WA`、`WB` 或 `all`。

```powershell
.\.cache\win\python\python.exe -B -X utf8 tools/cross/system_objects_test.py all --mode all --reboot
.\.cache\win\python\python.exe -B -X utf8 tools/cross/html_cards_test.py all --mode all --reboot
```

- [契约测试](../../tools/test-web-card.cpp)可在无盘临时来宾用可控时间测试恢复和到期。也检查超限回滚、重复字段、跨用户隔离、整批回滚、错误许可和重启后的旧确认失效。测试用 `step`、`alpha` 两个不按字典序排列的字段，交换视图位置后关闭，构造 v1 库，重启服务检查 v2 迁移后顺序仍为 `step`、`alpha`。
- [系统集成测试](../../tools/cross/system_objects_test.py)经临时 HTTPS 服务派发工具，正常关机后使用同一临时盘、无模拟证书、无模型凭据重新开机。`AIOS_CARD_EVIDENCE=1` 另存试验截图和固定的四个工具定义到 `build`。
- [HTML 回归](../../tools/cross/html_cards_test.py)检查撤权前后目录和投影。向两张卡提交样式变更，第二份文档的第二个标签包含禁止的 `onclick` 属性，位于该标签的第二个属性位置。模型收到 `op_index=1`、`element_index=1`、`attribute_index=1`。被拒的 SVG 元素没有属性序号，样式表错误没有元素序号。修正前原画面不变。[首版卡片回归](../../tools/cross/web_cards_test.py)检查旧格式、十卡批量操作、保存兼容与重开。

`ai canvas cards` 的 `cards` 行从零开始编号，0～3 是槽位、代次、视图修订和 VU 外框。4～7 是就绪、勾选数、滚动、最大化。8～10 是当前实例确认过保存或恢复、旧保存按钮授权和帧序号。11 是 Core 数据修订，12 是计时器的剩余秒数与运行标记。第 8 项不代表数据库里是否已有这条记录。`ai status` 的 `last_commits`、`feedback_rounds`、`object_result` 和 `web_issues` 用于区分模型提案、校验修正和已执行的操作。

这批验证覆盖 Windows 原生 QEMU。Mac UTM 尚未实测。到点通知、关机唤醒、跨设备同步和多视图并发编辑不在这批结果中。
