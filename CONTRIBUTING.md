# 参与 AIOS · Contributing to AIOS

[简体中文](#中文) · [English](#english) · [One key](#one-key) · [Checks](#checks) · [README](README.md) · [MIT](LICENSE)

## 中文

第一次参与，可以只带一个具体场景。比如做饭时，双手沾着面粉，你希望隔着半个厨房也能看见倒计时。你会留下多大的数字？暂停和重置该放多远，才不容易按错？

### 选一件你想做的事

| 方向 | 可以从这里开始 | 什么结果最有帮助 |
| --- | --- | --- |
| 交互设计 | 给同一张计时卡画出桌面版和远距离可读版 | 标出两个状态下最重要的数字、按钮和误触风险。一张手绘图就够 |
| 中文与英文 | 从 [Windows 入门](docs/learning/33-windows-cross.md)挑一段，写出你能照着操作的英文版 | 写明跑过哪条命令、看到了什么。没试过的步骤也请注明 |
| 窗口与输入 | 在两种分辨率下，把 Orbit 小地址框拖到右边缘，再输入网址 | 记录落点、焦点和缩放比例。可从[输入采集](src/display.cpp)与[窗口管理](src/window_manager.hpp)排查 |
| 系统与模型 | 沿着[按键测试](tools/cross/keypad_test.py)追踪一次 `calculator.press` | 给一个边界情况补测试，说明显示值和对象修订是否应该变化 |

有想法可以[提交 Issue](https://github.com/tanguoran/AIOS/issues/new)。报告问题时附上最短复现步骤、预期和实际结果。若涉及虚拟机，请写明提交号、宿主系统、来宾架构、启动命令、分辨率和联网状态。请隐去账号、私聊、密钥、登录二维码和个人文件，保留最少的脱敏日志。

### 提交改动

1. 当前 Windows 开发线是 `dev/windows-cross`。从包含目标功能的分支新建自己的分支，每个 PR 聚焦一项改动。涉及数据所有权或授权范围的设计，建议先在 Issue 里画出调用过程。
2. 选择下面对应的验证方式。测试请用临时盘和假凭据。文档改动可以只检查链接、示例命令和排版。
3. 新增或修改能力时，同步更新[能力全集](docs/capabilities.md)，写清楚谁能调用、谁保存数据、失败时会怎样。关掉视图、删除对象和提交业务操作要分别验证。
4. 提交 PR 时说明要解决的问题、改动前后差别、验证环境和未测范围。界面改动欢迎附上测试来宾的前后截图。不要提交虚拟机磁盘、内存快照或真实凭据。

[开发手册](DEVELOPMENT.md) · [路线图](docs/roadmap.md) · [跟踪一个按键](#one-key) · [验证命令](#checks)

## English

A first contribution can start with a situation you know well. Imagine a timer you need to read from across the kitchen with flour on your hands. How big should the digits be? How far apart should Pause and Reset sit to prevent a bad tap?

### Pick a starting point

| Interest | Try this | What helps us review it |
| --- | --- | --- |
| Interaction design | Sketch a timer for a desk and another for viewing across a room | Mark the most important number, the controls and any likely misclicks. A pencil sketch works. |
| Translation | Translate a section of the [Windows guide](docs/learning/33-windows-cross.md) | Include the command you ran and what you saw. Flag any steps you couldn't try. |
| Window management | Drag Orbit's compact address bar to the right edge at two resolutions, then type into it | Report where it landed, which window received the keys and the scale. Start with [input](src/display.cpp) and the [window manager](src/window_manager.hpp). |
| Systems and AI | Follow one `calculator.press` through the [keypad test](tools/cross/keypad_test.py) | Add an edge case and say whether the display and the stored object's revision should change. |

[Open an issue](https://github.com/tanguoran/AIOS/issues/new) with a sketch or the shortest steps that reproduce the problem, what you expected and what happened. For VM reports, include the commit, host OS, guest architecture, launch command, resolution and network mode. Redact account details, private messages, API keys, QR codes and personal files. Share only the relevant log lines.

### Send a change

1. Windows development currently lives on `dev/windows-cross`. Branch from the version that contains the feature and keep each pull request focused. For changes to data ownership or permissions, consider discussing the call flow in an issue first.
2. Choose a check below. Use temporary disks and fake credentials for testing. For docs, verify links, examples and formatting.
3. If a capability changes, update the [capability catalog](docs/capabilities.md) in the same PR. Document who can invoke it, where state lives and how failures surface. Test closing a view, deleting a record and committing an action separately.
4. In the PR, explain the problem, what changed, where you tested and what remains unverified. Before-and-after captures from a test guest are welcome. Leave disks, memory snapshots and credentials out of Git.

Most of the [developer manual](DEVELOPMENT.md) and [roadmap](docs/roadmap.md) are in Chinese. English issues, documentation and pull requests are welcome.

## One key

**从一个按键开始 · Follow a single keypress**

假设这张卡片已获准使用一个名为 `q` 的计算器字段。模型只需声明显示区和按键绑定。下面这段来自[能力全集](docs/capabilities.md)，在 AIOS 卡片里运行。

Given an authorized calculator field named `q`, this fragment binds a display and a key inside an AIOS card. The [card runtime](orbit/card_services.cpp) supplies the behavior.

```html
<output data-bind="calculator.expression" data-target="q"></output>
<output data-bind="calculator.result" data-target="q"></output>
<button data-action="calculator.press" data-target="q" data-key="7">7</button>
```

把 `data-key` 换成 `7*6` 会怎样？[按键测试](tools/cross/keypad_test.py)先确认整份无效提案被拒绝，再依次点 `7`、`×`、`6`、`=`，读回屏幕上的 42。Windows 完成首页的 Orbit 构建后，可用临时盘和模拟模型复现。

What happens if you change `data-key` to `7*6`? The [test](tools/cross/keypad_test.py) checks that AIOS rejects the entire invalid proposal. It then clicks four valid keys and checks the pixels for 42. After the Windows Orbit build in the README, run it with a simulated model and a temporary disk.

```powershell
.\.cache\win\python\python.exe -B -X utf8 tools/cross/keypad_test.py x86_64 --mode WA --reboot
```

## Checks

**不需要虚拟机或 API Key · No VM or API key required**

```sh
python3 -B tools/check-capabilities.py --check
python3 -B tools/test-capability-guide.py
```

Windows 初始化后可用 `.\AIOS.cmd test-capabilities` 完成这两步。On Windows, run `.\AIOS.cmd test-capabilities` after setup for both checks.

| 范围 · Scope | 先构建 · Build first | 验证 · Check |
| --- | --- | --- |
| 便携发行盘和本机密钥 · UEFI image and guest credentials | `.\AIOS.cmd portable-build all` | `.\AIOS.cmd portable-test all` |
| 基础系统与重启 · Base system and reboot | `.\AIOS.cmd build x86_64` | `.\AIOS.cmd test x86_64` |
| 十卡隔离 · Ten-card isolation | `.\AIOS.cmd orbit-build x86_64` | `.\AIOS.cmd test-cards x86_64` |
| 本地服务与设置 · Local services and settings | 上述两种构建 · Both builds | `.\AIOS.cmd test-services x86_64 --mode WA` |
| 窗口拖动 · Window dragging | `.\AIOS.cmd linux-build x86_64` | `.\AIOS.cmd test-drag x86_64` |

Windows 也可把构建和测试中的 `x86_64` 同时换为 `aarch64` 或 `all`。For ARM64 or both guests, replace `x86_64` in both columns with `aarch64` or `all`. [Mac 验证 · Mac checks](DEVELOPMENT.md#首次构建)
