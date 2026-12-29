# 44　从元素声明到模型直接设计 HTML 卡片

> 这份记录保留当时的实验行为。当前开发镜像已用[系统对象服务](45-system-objects.md)管理业务数据。绑定的清单与备忘录自动保存，倒计时跨关窗与重启继续运行。

## 在哪里运行

这一步属于 [v0.0.7 开发计划](../web-cards.md)。Windows 原生 QEMU 中的 AIOS 来宾运行 WPE WebKit。每张 UI 卡片拥有独立的 WebView，和 Orbit 网页使用两个不同的运行服务。WA、WB 都能调用相同的 `system.canvas` 目录。首次打开仍然只有 Orbit，测试食谱、计时器和样例均不在日常镜像里。

[调用链、文档格式与绑定清单](../html-cards.md)给出了完整示例。调试时按数据从上到下流动的顺序查找。

| 层 | 调试入口 | 要确认的事实 |
| --- | --- | --- |
| L5 | [提示与工具](../../src/web_card_tools.hpp)、[MCP 目录](../../src/conversation_mcp.cpp) | 板上是否有 `role=web_card`、`format=html`、本轮引用。工具目录是否包含 `canvas_web_apply`，已存在的卡片能否检查 |
| Agent Loop | [会话](../../src/conversation.cpp)、[上下文](../../src/conversation_context.cpp) | 调用 ID 与工具回执配对，失败反馈是否仍指向相同操作和目标。检查 `last_applies`、`last_commits`、`feedback_rounds`、`web_issues` |
| L6 | [卡片管理](../../orbit/card_manager.cpp)、[显示与命中](../../orbit/cards-host.hpp) | 先检查外框、修订、批次，再收齐绑定摘要、测量和帧版本。`web_display=verified` 要求实际完成写帧 |
| 离线文档 | [WPE 服务](../../orbit/cards-runtime.cpp)、[标记解析](../../orbit/widget-markup.hpp)、[SDK](../../orbit/widget-sdk.hpp) | 文档始终作为数据参数送入。核对 HTML / SVG 命名空间、可用属性、CSS、稳定 ID、数据绑定和按钮目标 |
| L4 | [Core](../../src/core.cpp) | 检查授权、一次真实激活、写入与回读。撤权、换版和关窗使旧授权失效 |

## 两组自然语言实测

用临时对象盘、空白 Orbit 和单独的启动实例。通过键盘输入需求，使用项目配置的 DeepSeek Flash、开启推理。没有把模板或预写事务传给模型。下表按三轮对话记录。每轮末尾的 `last_commits` 都为 1，`web_display` 都为 `verified`。测试结束执行 `ai off`，核对 `cloud=off key=missing` 并关机。

| x86-64 WA，1600 × 900 | 生成 | 追问 | 关闭 |
| --- | --- | --- | --- |
| 计时器 | [青绿色、15 分钟、进度圆环](evidence/44-timer.png)，修订 1 | [深蓝底、橙色环、增加提示](evidence/44-timer-edited.png)，修订 2。原实例继续走时 | `close the timer` 后卡片数为 0，Orbit 保留 |
| 回锅肉 | [中文食谱](evidence/44-recipe.png)，食材分两列 | [红色主题、步骤编号和复选框](evidence/44-recipe-edited.png)，原位修改 | `remove the recipe` 后卡片数为 0，Orbit 保留 |

计时器两句输入见[试用步骤](../html-cards.md#先试一下)。食谱输入原句如下。

> show me a recipe of huiguorou in chinese

> give this recipe a warm red theme with numbered steps and let me check off each step as i cook

| 初次生成 | 修改同一张卡 |
| --- | --- |
| [![回锅肉初版](evidence/44-recipe.png)](evidence/44-recipe.png) | [![编辑后的回锅肉](evidence/44-recipe-edited.png)](evidence/44-recipe-edited.png) |

这些图来自开发镜像 `d538b7581d56`。随后的构建补充了卡片内的 `html`、`body` 和 `:root` 样式作用域、按剩余秒数计算圆环进度和文档导航拦截。模型输出有变化，验收看实际行为和修订，不要求每次生成同一版式。

## 定位到的失败和处置

- 早期真实计时器请求在两次检索后返回 `unexpected_tools`，没有提交。旧诊断没有记录具体函数，不能据此断定模型尝试的是哪一个工具。检索结果现含剩余检索次数。当前目录之外的操作一律不执行。在先前有检索、没有任何写入尝试、上下文和授权仍然有效的前提下，单个未列出调用可以收到一次拒绝回执并重新选择。没有放宽混合批次或提交后重放限制。当前每题最多检索四次。模拟模型故意请求第五次检索，确认没有派发，随后通过合法的卡片补丁完成任务。
- 成功的计时器编辑有一次 `tool_markup`。模型返回的内部工具标记未显示给用户，受控恢复后只有一次提交。菜谱三轮首次写入均通过。真实模型输出仍有不确定性。
- 多卡预览共享各自原有的 WebView。第一张已试绘、第二张被拒绝时，服务中最新像素可能属于尚未提交的版本。现在合成器保留旧像素，待原文档、绑定和旧画面恢复后才结束回滚。输入只跟随已经写出的版本。失联或超时单独报告。
- 测试第二次授权计时时，两个截图数字都为 14:52，只有圆环边缘一个抗锯齿像素不同。验证暂停改为比较数字区域。另测运行时的数字变化、样式区域与真实按键。

## 本地复现

在 Windows 仓库根目录打开 PowerShell。常用命令如下。回归默认使用独立临时盘、模拟 HTTPS 和假凭据，不调用真实模型。

```powershell
.\AIOS.cmd orbit-build all
.\AIOS.cmd test-cards all
.\AIOS.cmd test-mcp all
.\AIOS.cmd orbit-test all
```

只复查 HTML 卡片及断电前保存、正常重启后恢复的路径可以用下面一条命令。`--mode` 可换成 `WA`、`WB` 或 `all`。

```powershell
.\.cache\win\python\python.exe -B -X utf8 tools/cross/html_cards_test.py all --mode WA --reboot
```

| 测试 | 覆盖范围 |
| --- | --- |
| [契约](../../tools/test-web-card.cpp) | 多行文本、大小、重复匹配、类型错误、非法绑定摘要、旧声明、授权和存储 |
| [模拟模型和真实 WPE](../../tools/cross/html_cards_test.py) | 两张卡使用相同 ID、私有草稿不外发、SVG、CSS 媒体查询、暂停状态、结构编辑、原子回滚、撤权、保存后重新打开。`--reboot` 再从同一临时盘冷启动 |
| [旧卡片](../../tools/cross/web_cards_test.py) | 原有元素声明、拖动、滚动、勾选、最大化、十张动态卡片的批量交换和关闭 |
| [十卡隔离](../../tools/cross/cards_test.py) | 独立固定负载，单卡阻塞期间检查其余九张的交互。这里的十张是测试文档，不能推断任意十张模型生成卡片的资源上限 |

`ai canvas cards` 输出卡片行、`html_count`、是否有待完成批次及时间与保存端口开关。行内字段依次为槽位、实例代次、修订、外框、就绪、勾选数、滚动量、最大化、已保存、保存授权和帧序号。`ai status` 仅使用受控状态码和计数检查本轮结果。不要将模型参数、手输内容、凭据或完整消息写入日志。

## 下一步

接入 [Orbit 混合卡片](../orbit.md#混合卡片验证)。先在同一外框留出通用内容槽和可信输入槽，再将系统地址编辑器、网页独立表面和已授权的导航动作分别挂接。以地址草稿未丢、布局调整不重载网页、键盘焦点可交还、关闭清理原会话作为验收条件。保留原生工具栏对照。外部 Wayland 窗口、30 卡资源验证与 Mac UTM 验收另算。
