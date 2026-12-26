# 38　怎么证明刚才关掉了时钟

2026-12-22。在白板上打开 Orbit、JST 动态时钟和开水白菜食谱。输入 `close the clock`，在处理过程中点击待答提示。成功时，时钟从场景树、已经显示的画面和鼠标命中区一起消失。其余窗口应保持原样。再问一遍时，白板上已经没有时钟，这一题不应提交任何修改。

## 真实来宾对照

Windows 原生 QEMU，x86-64 WA，1920×1080。临时对象盘，合成测试视图。用 QMP 输入普通问题并点击提示。通过真实 DeepSeek 选择窗口。串口只用于准备测试画布、检查结果和来宾管理。

| 时点 | 结果 |
| --- | --- |
| [旧版拒绝](evidence/38-rejected.png) | `c7bddc308591` 尝试关闭一次，零提交。时钟仍然可见 |
| [新版操作前](evidence/38-before.png) | `77f887bb7472` 有 Orbit、标题为 JST 的动态时间和食谱 |
| [首次关闭](evidence/38-closed.png) | 模型一次调用，一次提交。收尾出现 `tool_markup`，只补写答复。第 3 个请求后模型确认关闭一个窗口 |
| [同一问题再次提交](evidence/38-second.png) | 模型确认当前没有时钟，零工具、零提交。食谱和 Orbit 留在原地 |

另在 Orbit 已加载公开网页的临时来宾实测。首次准备阶段，要求模型打开网站的一次请求报 `unexpected_tools`，没有执行操作。未保存原始参数，不能从这个码推断具体是哪种组合。改用日常布局并在地址栏输入 `example.org` 后，正式的关闭请求用了两次模型请求，一次工具调用，一次提交。前后 `actions=1 document=1 shown_document=1`，网页没有被重新导航。测试结束核对 `cloud=off key=missing` 后关机。ARM64 只运行模拟 HTTPS，未在 Mac UTM 验证。

## 为什么会拒绝

单张截图能说明拒绝结果。要判断当时走的是哪条路径，还需要那一题的运行记录。下列两条故障可以独立复现。

1. 点击待答提示，旧版立即进入 `ui.reading`。系统为保护被阅读面板挡住的内容，禁止这时操作画布。即使请求携带正确的当前引用也会被拦截。保持请求、引用和画面不变，只去掉点击事件，旧版可以提交。现在[输入处理](../../src/protocol_main.cpp)只切换 `expandAnswer`，再次点击取消自动展开。完成后由 [Conversation::finish](../../src/conversation.cpp) 打开答复。真正的拖动、遮挡、取消和撤权仍受检查。
2. 旧版每次向模型发请求都为所有窗口分配新引用。一次只读检查或检索也会让前一个引用失效。[AgentTurn](../../src/agent_turn.hpp) 现在按同一问题中连续获准的窗口身份复用引用。身份包括根 ID、代次和内容修订。列表排序变化不改名。跨题、替换、内容变化或撤出候选集后不再沿用。每次依旧按新帧裁剪工具和候选窗口。

另有两个容易混淆的现象。第一，旧版把仅有 JST 标题和走时绑定的视图描述成普通内容。[场景摘要](../../src/conversation_context.cpp)采用实际显示的时间绑定或成对表针，结合正文和控制项判断角色。标题可以是 JST，带有时间戳的普通内容卡仍保留自身语义。第二，修复提交后曾在真实测试中观察到，重写答复时已经没有原始工具对话，模型把关闭后的列表当成了操作前的列表。现在正常收尾和重写都会收到相同的本题核验结果。`board.windows` 表示剩余窗口，`[AIOS receipt]` 给出本次状态、核验结果和已核验数量。重写没有工具权限。下一题不会继承本次关闭证明。

## 从输入到回执

- Linux 6.18 的 `read` 经 `drivers/input/evdev.c` 中的 `evdev_read` 读出键鼠输入。`connect` 经 `net/socket.c` 中的 `__sys_connect` 建立推理连接。进程内 MCP 通过函数分派。
- [系统 Canvas 提供方](../../src/conversation_mcp.cpp)根据模型给出的引用选取目标。[关闭事务](../../src/conversation_context.cpp)对整批检查授权、场景版本、交互、遮挡、身份和固定状态。只有全部通过才一次移除临时视图。没有按英文短语或标题自动删除的规则。
- 只有 `unknown_ref` 或 `invalid_targets` 且无提交、场景和候选范围不变时，允许模型用最新候选修正一次。可以放弃。首批包含有效和失效目标时，首批的有效部分也不会执行。提交后不重放。
- 写帧使用 `write`，对应 `drivers/video/fbdev/core/fb_chrdev.c` 的 `fb_write`。`dismissalVerified` 检查已移除的 ID 在场景、显示帧及命中区均不存在。系统在回答栏标明已核验的数量，正文由模型生成。无法确认显示时单独提示。

## 复现与排查

Windows 现有环境下运行下列命令。模拟 HTTPS 只连接测试夹具。

```powershell
.\AIOS.cmd build all
.\AIOS.cmd orbit-build all
.\AIOS.cmd test all
.\AIOS.cmd test-mcp all
```

本机基础版双架构测试通过。Orbit 构建为 x86-64 `77f887bb7472` 和 ARM64 `867de8f3aab1`，两套镜像的 WA、WB 均通过 MCP 全量场景和图形测试。两组结果分开核对。最初联跑时，新加的“再次提问”模拟响应误写了 SSE 结束标志的换行，导致验收脚本报错。修正夹具后单独运行 `dismiss_ui_test.py all --mode all`，四组均通过。另用 `tools/cross/context_test.py x86_64 --dismiss-only` 验证旧分阶段入口。宿主 `test-agent` 对窗口排序变化、撤出、编辑和替换的断言均通过。

只查一个场景时，可单独运行下面的脚本。

```powershell
.\.cache\win\python\python.exe -B -X utf8 tools/cross/mcp_test.py x86_64 --mode WA --case selective
.\.cache\win\python\python.exe -B -X utf8 tools/cross/dismiss_ui_test.py aarch64 --mode all
```

[第一组](../../tools/cross/mcp_test.py)检查只读后复用第一轮引用、跨题失效、拒绝后放弃、混合目标无部分提交、修正后只关指定视图和最后清空。[第二组](../../tools/cross/dismiss_ui_test.py)在模型回复前暂停模拟服务，用真实键鼠路径点击待答提示，再恢复响应。WA 检查普通回复。WB 注入损坏的收尾文本并检查重写请求。额外对比时钟标题区、食谱和浏览器工具栏的像素。再次提交原句，断言新问题中没有上一题的核验字段，也没有新的写入。

串口 `ai status` 先看 `last_applies`、`last_commits`，再核对 `dismissal`、`dismissed_count`。有拒绝时查 `dismiss_issue` 和 `dismiss_retry`。`last_issue=tool_markup` 与 `last_outcome=done` 可以同时出现，表示已恢复。排查不需要采集密钥、工具原文或推理过程。

后续[学习记录 39](39-window-actions.md)记录新窗口操作。默认入口对用户指定的固定或遮挡卡片继续发放引用，Orbit 外框也可以通过系统工具管理。
