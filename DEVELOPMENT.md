# AIOS 开发手册

[中文首页](README.zh-CN.md) · [English](README.md) · [参与贡献](CONTRIBUTING.md) · [Windows 构建](#windows-双架构开发) · [Mac 日常机](#在-mac-开启-ai) · [首次构建](#首次构建) · [内核调试](#内核调试) · [源码导读](#从哪里读代码)

本手册保留 v0.0.6 基线、v0.0.7 开发进度和较早版本的复现实验。命令均从仓库根目录执行。首次体验可直接[导入 v0.0.7-preview.1 的 UEFI 磁盘](docs/learning/58-uefi.md)。复现历史实验前，先确认目标虚拟机和数据盘。

## 日常功能与实验入口

**[系统应用与 Core 能力全集](docs/capabilities.md)**　查询 Core 注册名、MCP 工具、系统应用动作、卡片绑定和 Orbit 端口。开发线的 [卡片与设置](docs/learning/48-settings-keypad.md) 支持顶栏 **设置 F6**，也可以说 `打开深色模式` 单独显示开关，或说 `give me a button type of calculator` 生成可离线按键的计算器。新增能力须同次更新清单。

[项目交接与当前边界](docs/project-brief.md) · [Windows 双架构虚拟机](docs/learning/33-windows-cross.md) · [Mac 日常机](docs/learning/32-daily-aios.md) · [底部程序坞](docs/dock.md) · [Linux 原生应用 · 微信](docs/linux-apps.md)

**[在白板上试微信 Linux 版](docs/learning/51-linux-online.md)**　Windows 首次构建用 `.\AIOS.cmd linux-build all`。Intel/AMD 电脑双击 [AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd)，ARM64 交叉测试用 [AIOS-Linux-Online-ARM64.cmd](AIOS-Linux-Online-ARM64.cmd)。按 **F7**，点绿色微信图标。微信和 Orbit 可联网，DeepSeek 沿用本项目已有配置。微信资料保存在独立的 64 GiB 按需增长盘。原[离线实验入口](docs/learning/50-linux-apps.md)和日常 AIOS 各用自己的数据盘。

**[下一版 v0.0.7 · 独立 WebView 卡片](docs/web-cards.md)**　应用提供能力，AI 创造界面，操作系统管理运行环境。Windows 的 Orbit 开发镜像已接入 [AI 直接编写 HTML、CSS 和 SVG 的交互卡片](docs/html-cards.md)。构建后双击已配置 DeepSeek 的 `AIOS.cmd`，点输入球或按 `/`，试试 `show me a checklist recipe for huiguorou in Chinese and a 15 minute timer`。勾选两步，拖动菜谱，再点输入球说 `make the remaining steps larger`。Orbit 开机只在顶栏下方左上角显示空地址框。输入网址按 Enter 即可浏览，按 `F1` 可展开空白浏览器。`.\AIOS.cmd run-cards` 可另开 [P0 固定十卡离线实验](docs/learning/42-surface-cards.md)。

**[恢复上次的桌面](docs/learning/49-desktop-restore.md)**　正常关机，下次用同一架构、同一模式打开。原生 Canvas 和 WebView 内容卡片会在本机恢复，包含纯展示卡片。已关闭的卡片、设置面板和网页不会重开。按 `F6` 可打开设置。[关机前](docs/learning/evidence/49-shutdown.png) · [重启后](docs/learning/evidence/49-restored.png)

**[个人对象服务](docs/system-objects.md)**　基础版和 Orbit 共用 Core 与 SQLite，关掉模型或卡片也能工作。用 WA 时可以说 `show me an editable packing memo and a five minute timer`。在备忘录中打字，改外观后关掉，按 `F3` 重新打开。已绑定的正文、清单文字和勾选自动保存在当前虚拟机。运行中的倒计时跨关窗和重启继续走，删除记录需另行确认。[实测截图与调试入口](docs/learning/46-personal-core.md)。

**[本机系统服务](docs/local-services.md)**　试试 `Schedule a 30 minute review at 10am on 2030-01-16 in Tokyo. Show it with a live New York clock.`。`F4` 打开到期列表，点「月历」选日期或点「日历」看当天安排，`F5` 按类型和正文查本机资料。时区默认为东京，关机期间错过的提醒静默入列。另有闹钟、秒表与分圈、通讯录、手记、纯文稿、计算器、单位换算和来宾资源读数。见[服务能力、调用链和绑定](docs/local-services.md)及[双架构验证方法](docs/learning/47-local-services.md)。

**The entire computer is a whiteboard.** 直接在 AIOS 的 ARM64 Linux 来宾中提问。简单问题可以只回答，适合图解时由模型提出结构化操作，本地按体素（VU）布局并绘制。文字和精确输入保留原生精度。参见[愿景](docs/vision.md)、[系统架构](docs/architecture.md)、[上下文机制](docs/context-engine.md)与[实测进度](docs/progress.md)。

**当前默认模型入口**　模型可以连续查询系统、Canvas 和 Orbit，再根据真实回执决定下一步。可先看[架构与调用过程](docs/agent-architecture.md)、[Canvas 和系统工具的 JSON Schema](docs/learning/evidence/40-system-capabilities.json)、[个人对象与 Web 卡片的实际工具参数](docs/learning/evidence/46-tools.json)、[本机六项服务工具](docs/learning/evidence/47-tools.json)、[Orbit 控件与预制件](docs/learning/evidence/37-orbit-capabilities.json)。用 `.\AIOS.cmd orbit-build all` 和 `.\AIOS.cmd test-mcp all` 在临时来宾复现[端到端实验](docs/learning/37-mcp.md)。

## Windows 双架构开发

双击 [AIOS.cmd](AIOS.cmd) 直接打开原生 QEMU 的 x86-64 图形来宾。按 `H` 看帮助，按 `T` 显隐东京时钟。连接模型后可按 `/` 提问。首次部署依次运行 `.\AIOS.cmd setup`、`.\AIOS.cmd build all`、`.\AIOS.cmd test all`。ARM64 用 `.\AIOS.cmd run aarch64`。两套镜像共用 C++ 源码，单独保存对象盘，首次配置前默认离线。见[编译、调试、发行与协作记录](docs/learning/33-windows-cross.md)。

**在 AIOS 里打开 Orbit**。首次构建运行 `.\AIOS.cmd orbit-build all`。日常直接双击 [AIOS-Orbit.cmd](AIOS-Orbit.cmd) 或 [AIOS-Orbit-ARM64.cmd](AIOS-Orbit-ARM64.cmd)，在来宾按 Ctrl+L，输入 `www.kernel.org` 并回车。手动浏览无需密钥。已配置云端时双击 [AIOS.cmd](AIOS.cmd) 进入 WA，按 / 后输入 `open www.kernel.org in orbit`。Orbit 数据盘独立，原画布仍用 `.\AIOS.cmd run`。详见[浏览、媒体与发行](docs/learning/33-windows-cross.md#在-windows-使用-orbit)。

**Windows 一键连接 DeepSeek Flash。** 首次正常关闭旧窗口，双击 [AIOS-DeepSeek.cmd](AIOS-DeepSeek.cmd)，在隐藏提示处输入自己的 API Key。验证后保存在本机，今后双击 [AIOS.cmd](AIOS.cmd) 自动联网开启云端。启动过程不提问。主动提问可能计费。临时离线用 `.\AIOS.cmd run`，删除保存的设置用 `.\AIOS.cmd deepseek forget`。详见[一键连接和取消](docs/learning/33-windows-cross.md#一键连接-deepseek-flash)。

双击 [AIOS-Display.cmd](AIOS-Display.cmd) 选择分辨率或输入自定义宽高。默认 1280×800，下次启动生效。也可用 `.\AIOS.cmd resolution 1920x1080` 保存，或用 `.\AIOS.cmd run aarch64 --resolution 2560x1440` 只改本次启动。

[通过 AI 操作白板](docs/learning/39-window-actions.md)　可以说 `close orbit`、`minimize orbit`、`把右侧食谱移到左上角` 或 `关闭被挡住的时钟`。拖动、固定和遮挡不影响明确指定对象。**关闭 Orbit 会直接结束会话，清除浏览历史和未提交的输入。** 想保留网页和草稿，请用 `minimize orbit`。

[全屏白板与 Orbit 操作](docs/learning/36-workspace.md)　点标题栏的方框可铺满系统顶栏下方。点减号保留网页，点 × [直接关闭](docs/learning/40-board-motion.md)，原位留下可拖动的空地址框。普通卡片悬停或选中后可点 ×。卡片和应用在[左上网格点展开与收回](docs/learning/40-board-motion.md#从网格点展开)。对模型说 `Use the reading preset in Orbit` 可以切换阅读版，也有[日常](docs/learning/evidence/36-daily.png)和[紧凑](docs/learning/evidence/36-compact.png)版。

## 在 Mac 开启 AI

**双击根目录的 [ai.command](ai.command) 即可。** 脚本会打开 UTM，启动唯一的日常虚拟机 **AIOS**，等来宾就绪后自动开启 AI。看到顶栏的「网络已连接」和「云端开启」就可以用输入球提问。已经开启时再次双击会保留画布和会话。终端入口始终为 `./ai.command`。

- 日常机沿用原 Media A 的包 `out/AIOS-OrbitMediaA.utm`、UUID 和对象盘。显示名现为 AIOS。早期同名的 `out/AIOS.utm` 是串口实验，启动器不会使用它。
- 只检查已运行来宾的第二串口用 `./ai.command --check`，不会开机或读取凭据。已暂停或正在关机时请先恢复或等关机完成。密钥由宿主运行时提供，脚本不会自动提问。用户提交问题才会调用云端并可能计费。
- 开发者首次部署或升级时，在来宾正常关机后执行 `make utm`。按原路径更新启动文件，保留 UUID、配置和对象盘。日常双击无需编译。旧版只作历史实验，恢复时可在 Finder 单独打开对应包。

[凭据来源与关闭方式](#历史入口-aios-cloud-与联网说明) · [启动验证与排查](docs/learning/32-daily-aios.md)

## 架构与实现

AIOS 正式采用 **Object、Capability、Prefab、View** 四个概念。App 可以提供业务能力和领域预制件，个人 AI 决定怎样组合，Canvas Runtime 在本地生成和维护视图。

| 想了解的内容 | 阅读入口 |
| --- | --- |
| 系统中谁负责推理、输入与业务授权 | [个人 AI 与画布的协作](docs/architecture.md#个人-ai-与画布的协作) |
| A 模式怎样脱离四方向导航栏 | [通用图元、控件、表面与业务绑定的重构设计](docs/canvas-a-refactor.md) · 待实现 |
| 首个自带 App 如何用 WPE WebKit 验证三种接入 | [Orbit 实测与排查](docs/learning/26-orbit.md) · [App Surface](docs/app-surface.md) · [Web Runtime](docs/web-runtime.md) |
| AI 如何理解当前画布、整理任务并核对显示结果 | [四项选择与东京案例](docs/canvas-planning.md) · [Context Engine](docs/context-engine.md) · [结果核验](docs/result-verification.md) |
| Bubble 如何提供消息气泡，用户如何保存组合 | [第三方软件开发框架与 Prefab](docs/application-framework.md) |
| AI 画出的控件怎样接到真实业务 | [Canvas Protocol 0.3 设计稿](docs/canvas-protocol-0.3.md) · [Bubble 自由绑定与预绑定收发推演](docs/canvas-protocol-0.3-bubble.md) · 已实现 Orbit 子集，Bubble 仍为设计 |
| App 如何保留自己的整套界面，甚至只以普通窗口接入 | [轻应用与独立窗口的容器边界](docs/app-surface.md) · Orbit C 已接入 |
| 当前模型能直接画什么 | [0.2 运行契约](docs/canvas-0.2-runtime.md)、[原子绘制与事件](docs/learning/19-canvas-composition.md)、[Prefab 与持久化](docs/learning/20-prefab.md) |
| 设计目标与已交付范围 | [Canvas Protocol 0.2](docs/canvas-protocol-0.2.md)、[分项验收](docs/roadmap.md#canvas-protocol-02-验收) |

## 在 UTM 使用 Orbit

在 AIOS 中可以直接说“打开 www.kernel.org，地址栏和前往按钮放在窗口外上方，后退、前进和刷新放在窗口外左侧”。重启后临时布局会清空。已生成的控件在关闭推理后仍可操作。F2 收起，F1 恢复。按 Ctrl+L 输入公开的 HTTPS 视频网址，回车或点右箭头。点击新窗口链接时会复用当前标签，可以后退。站点的登录、地区、画质和预览时长限制仍然有效。

在 Mac 项目目录通过串口提交中文问题或关闭 AI，可使用以下维护命令。日常启动只需双击脚本。

```sh
python3 -B tools/utm-orbit.py WA --scene --media console 'ask 打开 www.kernel.org，地址栏和前往按钮放在窗口外上方。'
python3 -B tools/utm-orbit.py WA --scene --media console 'ai off'
```

[工作区与浮球](docs/learning/29-canvas-overlay.md) · [窗口外控件](docs/learning/30-external-controls.md) · [视频播放与故障定位](docs/learning/31-orbit-media.md)

## 历史实验与对照测试

下方各实验保留当时的打包和专用连接工具，仅供复现。它们不参与日常启动。打开历史包会重新添加该包的快捷方式。

### 用自然语言打开公网网页

在常规 WA 或 WB 中，输入 `change the layout` 可以只调整 Orbit 的地址栏和按钮。工具栏尚未安装时也能用。WA 可指定 `Move the Orbit toolbar to the bottom`，WB 可选紧凑或普通样式。控件重排保留浏览会话、窗口外框和白板上的其他对象。若模型需要澄清，界面会显示模型的追问。

**常规 WA 可在窗口内自由组合页面、图元、控件和预制件，WB 可组合预绑定组件与装饰。** 两者都使用真实 WPE，W 保留独立手动浏览。三种模式通过[共享 Canvas](docs/learning/35-native-canvas.md)显示。独立实验还支持窗口外控件。以下命令在 Mac 的项目根目录执行。按实际使用的模式选一组，真实推理可能计费。

如果虚拟机已在运行，直接连接并提问。中文通过第一串口输入，UTM 窗口里也可以点底部小球输入英文。焦点在网页内时先按 Ctrl+Esc 交还画布。

```sh
make connect-orbit ORBIT_MODE=WA
python3 -B tools/utm-orbit.py WA console 'ask 帮我打开 www.kernel.org，浏览器导航栏放在底部，保留后退、前进和刷新。'
python3 -B tools/utm-orbit.py WA console 'ask 把导航栏移到左边，地址栏放在最上面，不要重新加载。'
python3 -B tools/utm-orbit.py WA console 'ai orbit status'
python3 -B tools/utm-orbit.py WA console 'ai off'
```

```sh
make connect-orbit ORBIT_MODE=WB
python3 -B tools/utm-orbit.py WB console 'ask 帮我打开 Debian 官网，浏览器的导航栏尽量紧凑一点，把空间留给正文。'
python3 -B tools/utm-orbit.py WB console 'ai off'
```

`ai off` 清理推理凭据与历史。已安装的控件可以继续使用。F2 收起，F1 恢复，收起后网页仍可联网。点 × 或让 AI 关闭 Orbit 会直接结束会话，在小地址框提交新网址可启动下一次会话。

首次打包或更新只对**已关机**的对应实例执行以下命令。打开包后在 UTM 启动该来宾。

```sh
make utm-orbit ORBIT_MODE=WA
open -a UTM "$PWD/out/AIOS-OrbitWebA.utm"
make utm-orbit ORBIT_MODE=WB
open -a UTM "$PWD/out/AIOS-OrbitWebB.utm"
```

建议提供准确域名，或用空格隔开的完整 ASCII HTTPS 地址。使用“打开某某官网”时，模型会选择一个候选主页域名。请核对标题栏，系统不保证模型认对了官网。当前每轮最多一个站点。只读公开资料，勿输入账户、密钥或其他敏感信息。详见[真实 DeepSeek 测试及截图](docs/learning/28-orbit-public-bindings.md)。

### 直接浏览公网

在 UTM 中选择 **AIOS Orbit Web**。点左上角空地址框，输入 `www.kernel.org` 并回车。要输入英文搜索词，按 `F1` 展开后用 **Ctrl+L**（Mac 键盘用 control）聚焦完整地址栏。浏览不需要模型、密钥或宿主浏览器。

| 操作 | 方式 |
| --- | --- |
| 跟随链接、滚动 | 直接在网页上点击、使用滚轮 |
| 后退、前进、刷新、停止加载 | 顶部按钮，或 Alt+左、Alt+右、Ctrl+R、Esc |
| 收起、恢复 | F2、F1。Mac 可配合 fn 键。收起仍保留页面，会话可继续联网 |
| 清空本次浏览状态 | 点 Orbit 右上角 ×，直接结束会话并留下空地址框。输入网址后按 Enter 或点箭头开启新会话 |
| 把键盘交还画布 | Ctrl+Esc |

地址栏接受英文键盘输入，中文网页可以正常阅读。裸域名补全为 HTTPS，搜索词按回车后发给 DuckDuckGo。标题栏标注已提交网页的域名。W 只访问公网域名的 HTTPS 443，使用 IPv4。局域网、纯 HTTP、下载和多标签暂不支持。音频输出请使用上面的 Media 包。实验版适合查资料，暂勿用于账号登录、支付或敏感数据。

首次在已有构建环境中生成独立 UTM 包可执行以下命令。已有实例日常使用直接在 UTM 启动即可。更新前先关掉对应来宾。

```sh
make utm-orbit-web
open -a UTM "$PWD/out/AIOS-OrbitWeb.utm"
```

`make test-orbit-policy` 在本机离线检查地址和网络规则。`make test-orbit-web` 会从独立的临时 QEMU 来宾访问 example.org 和 www.kernel.org。网络隔离、真实 UTM 截图、排查与验收见[学习记录 27](docs/learning/27-orbit-web.md)。

### 本地实验与三种 App 接入

**WPE WebKit 仅服务 Orbit。** 普通 AIOS 保持静态构建。首次使用按下文完成 `make setup`。在 Apple Silicon Mac 项目目录执行以下命令，首次构建需要下载锁定的 ARM64 包。每种模式各用一个独立的 2 GiB 来宾。更新某一包前先在该来宾正常关机。

```sh
make utm-orbit ORBIT_MODE=C
open -a UTM "$PWD/out/AIOS-OrbitC.utm"
```

在 UTM 启动 **AIOS Orbit C**。按 `F1` 展开浏览器，点击 **Open local site**，试用 **Explore buffers**、**Advance frame**、输入框和左上角后退。F2 收起，F1 恢复。点 × 直接关闭后，在小地址框输入 `127.0.0.1:8777/` 并回车开启新会话。Ctrl+L 编辑地址，Ctrl+Esc 把焦点交回画布。测试页只在浏览服务内部的 `http://127.0.0.1:8777/`，允许 `/buffers`、`/slow`、`/redirect`、`/missing`。A、B、C 均只使用本地站点。C 不需要模型。

B 让模型选预绑定导航栏，A 让模型选择原生控件、业务动作与排列。以下以 A 为例，替换成 B 时同时替换包名和模式字母。先启动新虚拟机，待网络就绪后再连接。真实推理会使用项目运行期凭据，可能计费。

```sh
make utm-orbit ORBIT_MODE=A
open -a UTM "$PWD/out/AIOS-OrbitA.utm"
# Start AIOS Orbit A in UTM before connecting.
make connect-orbit ORBIT_MODE=A
python3 -B tools/utm-orbit.py A console 'ask 我想用浏览器读网页，地址栏和前进、后退、刷新都放在底部。'
python3 -B tools/utm-orbit.py A console 'ai orbit status'
python3 -B tools/utm-orbit.py A console 'ai off'
```

绑定后点击地址框输入 `127.0.0.1:8777/`，回车或点前往。生成布局不会请求网页，关闭推理后仍可浏览。B 可问“我想用浏览器读网页，导航栏紧凑一点，多留些地方给正文。”正常关机用 `python3 -B tools/utm-orbit.py A console poweroff`，选择实际运行的模式。

- `make orbit-build` 生成 `out/orbit/`，不修改已有 UTM 包。构建脚本复用项目的 ARM64 Lima 编译机、Buildroot 交叉工具链和基础镜像，Web Runtime 单独链接 glibc。
- `make test-orbit` 验证宿主控件与独立 QEMU 的 USB 输入、页面和合成。`make test-orbit-extra` 另跑三次临时启动、30 次交互采样及一次性来宾的内容进程故障测试。两者不需要真实 API。详见[实测记录](docs/learning/26-orbit.md)。

## 在 UTM 让 DeepSeek 自己设计界面

使用运行中的 **AIOS Canvas 0.2**。首次打包与启动见下节。做真实模型实验时保持画布空白，跳过 `make dial02`。下面的命令在 Mac 项目目录执行。

```sh
python3 tools/utm-canvas02.py status
make connect02
python3 tools/utm-canvas02.py timeout 90000
python3 tools/utm-canvas02.py ask '设计一个极简的海边灯塔夜景，让我用开关控制光束。自由设计，最多用十二个图形，不用装饰。'
python3 tools/utm-canvas02.py inspect
python3 tools/utm-canvas02.py off
python3 tools/utm-canvas02.py status
```

`make connect02` 向第二串口注入凭据。自然语言问答都要连接模型，重复提问也会调用模型并可能计费。普通自适应会话会向 DeepSeek 发送本轮问题、近期短对话、白板窗口清单、工具描述与必要回执。第一串口的 `ask` 接收一行 UTF-8 问题，最多 256 字节。切勿把密钥放进问题或命令行。关闭云端后仍可点击已生成的光束开关。

若已在空白测试机按 C 清屏，画布会暂停主动绘图。明确希望恢复时使用 `python3 tools/utm-canvas02.py visuals-on`。查看[真实模型实测与截图](docs/learning/21-deepseek-live.md)了解如何区分模型回答、场景提交和点击结果。真实模型每次生成可能不同。

会话更新后，`status` 显示 `tool_policy=deadline turn_ms=120000`。同一问题不再限制累计模型请求和工具调用次数，仍有整轮超时、重复检测和单次传输限制。长任务可能增加费用，按 Esc 可中止。见[工具调用与排查](docs/learning/22-tool-chain.md)。

`visuals=adaptive` 表示联网会话使用 0.2 通用组合。只需说出要做的事。模型选择是否需要辅助，来宾按内容测量并试绘。串口的 `[proof_passed pass=0]` 表示首个候选通过，本地 `inspect` 的 `display_ready` 和 `display_revision` 用于确认写帧。用 `make test-assist` 运行不生成场景的宿主回归。见[四个场景的 UTM 前后对照](docs/learning/23-adaptive-canvas.md)。

### 让 AI 了解当前布局

**默认发送哪些信息**　普通自适应问答每次请求都会刷新 `[AIOS context]` 中的 `board.windows`。清单来自最近成功显示的画面，包含可见窗口的公开静态标题、类型、位置、大小和状态。只有获得发现授权的 A、B、WA、WB 模式会提供 Orbit 外框，C、W 保持私有。清单不含网页内容、地址、窗口正文或输入框内容。

**额外共享与撤销**　按 **K** 核对接收方，选「仅下一题」或「当前任务」可额外共享任务和相关布局。选「撤销共享」会清除会话历史，停发白板清单并停用画布工具。按 **G** 可查看、接受或撤销符合条件的重排。

例如 `remove memo` 也需要模型处理。明确指向唯一、未固定的原生 AI 窗口时，模型可调用一次 `canvas_dismiss`。来宾只移除该视图，保留已保存的数据。模型在下一次请求中依据 `board.dismissal` 回答是否已确认移除。

也可以在 Mac 终端用第一串口。下面的例子需要先执行一次 `make connect02`。只在测试机上分享允许发送的内容。

```sh
python3 -B tools/utm-canvas02.py share-once
python3 -B tools/utm-canvas02.py ask '东京在日本的什么位置？我不太熟悉日本的地理。'
python3 -B tools/utm-canvas02.py context
python3 -B tools/utm-canvas02.py status
python3 -B tools/utm-canvas02.py inspect
python3 -B tools/utm-canvas02.py off
```

若收到 `approval_required`，先按 G 处理，再关闭云端。授权颗粒度、如何选择视图、DeepSeek 与 MCP 的分工以及复现实验见[学习记录 25](docs/learning/25-context-planning.md)。

### 排查推理错误

先运行 `python3 -B tools/utm-canvas02.py status` 和 `python3 -B tools/utm-canvas02.py inspect`。前者可查最近一轮的协议细分原因、最终结果、请求、工具与提交次数，后者可核对场景和写帧修订。下一问、清除会话或关闭云端会清空上一轮诊断。提交成功后若收尾异常，来宾显示本地回执，不会重放该操作。提交前少数协议异常允许在同一题内续问一次，可能额外计费。

`make test-recovery` 仅用独立临时 QEMU 和本地模拟 HTTPS。真实 UTM 控制实验需显式使用 `verify-recovery`，它仅在本题提交后的下一次响应中省略结束标记。操作方法、诊断字段和限制见[学习记录 24](docs/learning/24-stream-recovery.md)。

## 在 UTM 运行指针时钟

已安装时直接打开 **AIOS Canvas 0.2**。首次生成或更新时，先让这台虚拟机正常关机，在项目根目录执行以下命令。

```sh
make build
make utm02
open -a UTM out/AIOS-Canvas02.utm
```

在 UTM 点 ▶。看到留白画布与底部提问球后，在 Mac 项目目录检查来宾。新启动时 `ai_nodes` 应为空，`scene_rev`、`viewport_rev`、`catalog_rev` 应依次为 0、1、1。满足这三个修订才执行第二行。

```sh
python3 tools/utm-canvas02.py inspect
make dial02
```

约十秒后，表盘出现。点「显示秒针」隐藏红色指针，数字时间继续更新。点「复位」恢复秒针，系统时间不变。可拖动窗口，也可以用 Tab 切换控件焦点、空格触发。再次检查能看到五个公开节点、70 个图元和唯一的预制件引用 `local/Toggle`。同一份请求不会重复覆盖已有场景。若串口超时先检查修订和画面。

[宿主请求生成器](tools/compose-dial.py) 生成 `out/host/dial.json`，经第一串口交给图形进程校验并绘制。测试数据留在宿主。来宾未注册表盘预设，也无需密钥。要尝试自己的组合，参见[最小请求](docs/canvas-0.2-runtime.md#最小请求)。本版两个串口均为 PTTY，第一串口也可供终端客户端独占使用，第二串口仅供密钥握手。

需要真实模型时才运行 `make connect02`，它会启用下文所述的云端传输与计费。只查握手用 `python3 -B tools/utm-connect.py --canvas02 --check`。指针时钟的 UTM 验收走本地协议，QEMU 自动验收用模拟 HTTPS，未验证真实模型生成表盘。

## 历史入口 AIOS Cloud 与联网说明

以下 `make canvas` 只更新独立的 **AIOS Cloud**。保留旧版时跳过打包。连接时要求包内启动文件与当前构建一致。Cloud 的第一串口为 UTM 终端，可从「显示」菜单切换。

```sh
make canvas
open out/AIOS-Cloud.utm
```

等来宾启动后，在 Mac 的项目目录执行 `make connect`。它只对当前工程的运行中虚拟机生效，成功后右上角显示“云端开启”。**这个动作启用云端问答**，此后提交的问题、最多三轮近期短文本对话、默认共享的白板窗口清单、工具定义及必要的工具结果会发往 [DeepSeek 兼容接口](https://api-docs.deepseek.com/zh-cn/)。默认使用 `deepseek-flash`。开机本身只配置网络。需要模型时才会产生推理请求及可能的费用。

- 请在仓库外准备自己的密钥文件 `~/.config/aios/deepseek.key`，或通过 `AIOS_KEY_FILE` 指定个人文件路径。要求文件由本人持有，权限为 `0600`，拒绝符号链接。[凭据读取器](tools/credentials.py)只使用上面的个人文件，指定路径时不会回退到其他文件。UTM 和直接启动的 QEMU 都拒绝项目内的密钥路径。已有 Mac 请先完成[个人密钥配置](README.zh-CN.md#在-apple-silicon-mac-上启动)再拉取更新，曾经提交过的密钥应在服务商处撤销并更换。第二串口仅用于运行时注入，重启后重新连接。
- 也可以在 UTM **第一串口**先运行 `ai status` 核对服务地址，单独输入 `ai key`，等无回显提示后输入凭据，最后输入 `ai on`。不要把密钥拼在命令后。输入 `ai off` 关闭云端并清除密钥、授权和短历史。关机前避免保存含密钥的运行内存或快照。
- 离线可用 `T` 显隐东京时钟，`S` 设置闹钟，`V` 切换仅文字，`C` 清空视图，`H` 查看帮助。未连接模型时提问会收到 `Inference unavailable. Connect a model.`。`ai local` 已移除。

## 在画布上提问

点击**底部小球**或按 `/`，输入条随内容展开。图形键盘支持基础英文、数字与部分标点。按 Enter 或点箭头发送，`Esc` 放弃草稿或停止生成。点回答摘要可翻页。拖动卡片时左上角吸附到 3 VU 网格。

| 试着问 | 预期交互 |
| --- | --- |
| `show me the time` | 显示持续走时的东京时钟，已有时钟会复用。`what time is it` 可以直接答时间 |
| `compare linux pipes and shared memory for local ipc` | 模型可以选择比较卡。点不同标签看详情，切换在来宾完成，无需再请求模型 |
| `compare pipes and queues, text only` | 仅回答文字，保留原有视图 |

比较、解释步骤和排查瓶颈时，模型会优先考虑可操作的画布。适合展示却只得到文字时，会在本轮预算内最多追加一次展示复核，可能增加推理费用与等待时间。需要中文时在 UTM 第一串口逐条输入。

```text
ai status
ask 请显示东京时钟
ask Linux 的管道和共享内存分别适合什么任务？
ask 只用文字比较阻塞与非阻塞读取
```

| 命令 | 含义 |
| --- | --- |
| `ai help` / `ai status` | 查看命令，检查租约、服务、模型、密钥状态和短历史轮数 |
| `ai probe` | 无凭据请求 `/models`。HTTP 401 可用于确认 TLS 通路 |
| `ai endpoint HTTPS_BASE` | 改地址并清除原密钥与历史，须重新加载和启用。只允许 HTTPS |
| `ai model NAME` / `ai timeout MS` | 切换模型时清除历史。单次请求超时可设 500–120000 ms |
| `ai json QUESTION` | 向已启用的模型请求 JSON 对象 |
| `ai share status` / `ai share off` | 仅下一问可读取一次存储是否可用，或提前撤销。不会分享对象正文 |
| `ai cancel` / `ai forget` / `ai off` | 中断当前轮，清除短历史，或关闭云端。已发出的请求无法收回 |
| `ai visuals on` | 用户清空或禁止辅助图后，明确允许模型再次绘制 |

清画布、清会话、修改持久对象彼此独立。新包的 `Data/objects.img` 与旧的 **AIOS Canvas Protocol**、**AIOS Living Canvas**、**AIOS Phase 2**、**AIOS** 及命令行数据盘彼此独立。更新时沿用新包配置和对象盘，缺盘先恢复备份。不得用新镜像覆盖旧包。

## 历史实验 · 仅限 AIOS Canvas Protocol

下面的实验限于独立保留的 **AIOS Canvas Protocol**。AIOS Cloud 已移除演示入口、恢复快捷键和相机示例工具。


1. 点「新版」的绿色段或按 `2`，检查处理耗时从 8 到 9 ms。按 `3` 切回等待显示，从 4 到 16 ms。按 `D` 展开明细，查看还缺哪些证据。
2. 拖动右侧滑块或按左右键。等待设为 6 ms 时，总延迟为 10 + 9 + 6 = 25 ms。上面两行始终是 22 和 35 ms。右侧「复位」只重置等待值。
3. 拖动时钟或窗口标题，左上角会吸附到最近的背景点。蓝点和辅助线标出落点，顶栏显示 VU 坐标。松手放置，拖动中按 `Esc` 取消。按 `P` 固定分析和推演，再按 `C` 清空，固定窗口会保留。再次按 `P` 解除固定，按 `R` 恢复初始画布。`T` 显隐时钟，`H` 打开帮助。
4. 按 `S` 设置工作日闹钟，或按 `A` 切换。`Esc` 取消，确认写入才会更改保存值。周一至周五按东京时间在来宾运行时弹出图形提醒。暂不提供声音、关机唤醒或错过补发。

旧工作台的串口规则问答仅见[历史实验记录](docs/learning/13-protocol-workbench.md)。当前构建保留上述原生操作。离线输入 `ask 东京现在几点` 会提示连接模型。`make run` 只启动串口，没有工作台接收 `ask`。

### 旧版图形实验

已保留的 `out/AIOS-Canvas.utm` 可体验 v0.0.3。`T` 调节旧版装饰，`R` 重组，`0` 重置，双击媒体聚焦，空格播放，`C` 清空或恢复。仅旧版图形机用 `get canvas_checks` 查看清单勾选位图。详见[显示与输入实验](docs/learning/10-living-canvas.md)和[素材清单](prototype/media/credits.md)。

## 串口与 Core 实验

`make run` 用相同内核与 initramfs 启动独立的串口调试机，欢迎语为 `Welcome to AIOS v0.0.6`。调试机与 `make debug` 共用 `out/state/objects.img`，和 UTM 包内数据相互独立。切勿让两台运行中的虚拟机写同一块盘。正常退出用 `poweroff`，仅在命令行 QEMU 卡死时用 Ctrl+A 再按 X 强退。

### 一次完整实验

逐行输入以下命令。先确认 `status` 中 `uid=1000`、`storage=ready` 且两个 PID 不同。用 `list` 确认实验键尚未使用，写入已有键会更新内容。

```text
status
caps
list
watch
put lab Hello AIOS
get lab
clear
get lab
admin
unwatch
reboot
```

- 订阅后第一次写入 `lab` 会显示 `EVENT <请求号> object.changed lab 1` 和 `OK <请求号> lab 1`。最后的 1 是对象修订号。
- `clear` 只清空终端显示。普通 Shell 调用 `admin` 时，`ERR <请求号> denied` 表示权限检查生效。
- 等重新出现欢迎语后输入 `get lab`，确认内容和修订号保持不变。订阅随连接结束，重新执行 `watch` 才能继续收到通知。输入 `poweroff` 正常关机。

`help` 提供完整命令列表。键可用 1 至 32 个 ASCII 字母、数字、下划线或短横线。每个 UID 最多保存 64 个键，每个值为 1 至 256 字节的单行 UTF-8 文本。只保留最新值。没有删除命令、加密或历史版本恢复，实验时请使用非敏感数据。

## 首次构建

支持已验证的 Apple Silicon macOS 环境。需要 Xcode 命令行工具、Git、Python 3.9 或更新版本、curl，以及 UTM.app 或 PATH 中带 HVF 的 qemu-system-aarch64。首次下载需要外网。构建机配置 10 个虚拟 CPU、12 GiB 内存、45 GiB 稀疏虚拟磁盘。目标机使用 2 个虚拟 CPU，图形版分配 768 MiB，串口版 512 MiB。构建时使用 Mac 的 CoreText 生成字形掩码，并校验下载的 FFmpeg 转码工具。具体版本与实测记录见 [进度](docs/progress.md)。

```sh
make setup
make build
make test
make test-render
make test-protocol
make test-cloud
make test-canvas02
make utm02
open -a UTM out/AIOS-Canvas02.utm
```

| 命令 | 行为 |
| --- | --- |
| `make setup` | 检查 HVF，准备 QEMU 入口、Lima、Debian 及 Buildroot。apt 和 sudo 只在专用构建机内使用 |
| `make build` | 同步构建输入，运行 Buildroot，校验并导出镜像、调试符号与依赖清单。首次自动准备环境 |
| `make utm02` / `make dial02` | 打包独立的 Canvas 0.2 来宾，或向已启动的空画布提交指针时钟 |
| `make test-composition` / `make test-canvas02` | 宿主组合与目录测试，或 QEMU 模拟工具调用、图像与输入、用户模板冷启动重绑 |
| `./ai.command` | 自动启动唯一的日常机 AIOS，等待画布就绪并开启 AI |
| `make utm` | 生成或更新日常 AIOS 包，已有来宾须先正常关机 |
| `make canvas` | 历史 Cloud 专用打包入口 |
| `./ai.command --check` | 仅验证第二串口握手，不读取凭据 |
| `make run-cloud` | 直接用 QEMU 启动联网图形机。详情与 VNC 回环访问注意事项见[网络实验](docs/learning/14-network.md) |
| `make test-ai` / `make test-cloud` | 宿主推理与工具单测，或在临时来宾内使用独立 HTTPS 服务做整链回归 |
| `make test-planning` / `make test-assist` | 宿主验证上下文隔离、任务、帧证据、重排与多倍率试绘 |
| `make test-context-guest` | 临时来宾逐次验证 HTTPS 摘要、撤权与工具白名单，已纳入 `make test-cloud` |
| `make test-online` / `make test-live` | 前者无密钥探测 DeepSeek。后者会凭本地密钥向 DeepSeek 提交显示时间和 Linux IPC 比较两个问题，可能计费。均不随普通测试运行 |
| `make test-media` | 构建后在宿主校验三张照片与视频的全部帧 |
| `make test-protocol-cli` | 宿主独立 JSON 行协议实验，不连接虚拟机 |
| `make test-render` | 宿主按 8 和 16 px/VU 检查布局、渲染与命中，另以 8.5 px/VU 检查吸附预览与提交的一致性 |
| `make test-protocol` | 临时数据盘和受控 RTC，验证无模型时提问不改变画面，以及原生输入、提醒、清屏和重启 |
| `make test-canvas` | 用临时盘启动旧版图形来宾，经 QMP 注入键鼠、抓取帧并检查重启恢复 |
| `make run` | 使用 HVF 启动串口版。初次或输入更新时触发构建。可用 `make run ACCEL=tcg` 切换软件模拟 |
| `make debug` | 暂停在启动前，用 TCG 在 127.0.0.1 的 1234 端口等待调试器 |
| `make test-host` | 执行本机 Canvas Protocol、场景、JSON、对象存储、IPC 及 Shell 多进程测试，不启动虚拟机 |
| `make test` | 执行宿主测试、核对产物哈希，用真实 QEMU 串口验证权限、事件、服务恢复、重启、冷启动与缺盘降级。可加 `ACCEL=tcg` |
| `make clean` | 清理本仓库的 out/images 与 out/host，保留 UTM 包、数据盘、日志、缓存和构建机内的工具链 |

串口调试机没有网卡，联网图形机独立配置 VirtIO 网卡。内核启用本地 Unix 套接字和 VirtIO 块设备。项目仅通过 SSH 向构建机传送所需的源码和配置，不挂载 Mac 目录。Lima 在 `~/.lima/aios-build` 管理虚拟磁盘。使用其他开发目录时应隔离 `LIMA_HOME`，避免同名实例混用。构建机可在编译结束后独立停止，已有镜像仍可运行。下次构建会自动启动它。

```sh
.cache/lima/bin/limactl list
.cache/lima/bin/limactl stop aios-build
```

## 产物和诊断

- [版本与 SHA-256](tools/versions.sh) 固定 Lima、Debian 云镜像和 Buildroot。内核版本来自 [defconfig](configs/aios_defconfig)，哈希取自同版本 Buildroot 的 `board/qemu/patches/linux/linux.hash`。BusyBox 与工具链按 Buildroot 自带的包配方和校验文件构建。
- `out/images/Image` 和 `out/images/rootfs.cpio.gz` 是启动所需的两个文件。QEMU 自动提供设备树。独立的 `data-empty.img.gz` 是空白 ext4 模板。缺盘仍可启动，但对象读写返回 `storage`。
- `out/images/` 同时保留带符号的 `vmlinux`、三份完整配置、根文件清单、Core ELF 信息、Buildroot 依赖 JSON、构建机包版本与 SHA256SUMS。运行 `(cd out/images && shasum -a 256 -c SHA256SUMS)` 可复查。
- `build/logs/` 下的 `setup.log`、`build.log`、`protocol-serial-hvf.log` 和 `protocol-serial-tcg.log` 分别记录环境准备、构建和两种加速模式下的串口测试。协议图形测试生成 `protocol-serial.log` 和 `canvas-protocol-*.png`，旧版使用 `canvas-serial.log`。若 UTM 更新后无法链接或启动，先看 [QEMU 入口说明](docs/qemu-host.md) 并重新运行 `make setup`。

## 内核调试

在一个终端执行 `make debug`。启动后没有新的串口输出属于正常现象。另一个终端在项目根加载相同构建的 vmlinux，连接 QEMU 的 GDB 远程接口。内核配置关闭了 KASLR，便于使用链接地址。调试端口只监听本机，调试期间可控制整个来宾。

在第二个终端使用 Xcode 自带的 LLDB。硬件断点允许调试器在内核虚拟地址尚未映射时预先设断。以下命令已在本机实测。

```sh
lldb --no-lldbinit
```

```text
platform select remote-linux
target create out/images/vmlinux
gdb-remote 127.0.0.1:1234
register read pc
breakpoint set --hardware --name start_kernel
continue
register read pc
bt 3
breakpoint delete --force
process detach
quit
```

断开后回到第一个终端，等 `AIOS >` 出现，输入 `poweroff`。本机已经在 `.cache/kernel-src` 备好启动、串口和系统调用相关源码。加载 vmlinux 后在 LLDB 里执行以下命令即可看到源码。

```text
settings set target.source-map buildroot/build/linux-6.18.7 .cache/kernel-src
source list -n start_kernel
```

若在新工作区需要重新取出启动路径源码，可在构建机运行期间从 Mac 项目根执行以下命令。

```sh
mkdir -p .cache/kernel-src
.cache/lima/bin/limactl shell --workdir / aios-build -- bash -ec \
  'cd ~/aios/output/build/linux-6.18.7 && tar cf - init/main.c init/initramfs.c arch/arm64/kernel/head.S drivers/tty/serial/amba-pl011.c' \
  | tar xf - -C .cache/kernel-src
```

## 从哪里读代码

1. [产品愿景](docs/vision.md) · [系统架构](docs/architecture.md) · [路线与阶段验收](docs/roadmap.md) · [技术决策](docs/decisions.md) · [协作约定](AGENTS.md)
2. [构建与工具链](docs/learning/01-buildroot.md) · [ARM64 入口](docs/learning/02-arm64-boot.md) · [initramfs 与 PID 1](docs/learning/03-initramfs.md) · [串口与 Core](docs/learning/04-core-shell.md) · [设备树与 PL011 实验](docs/learning/05-device-tree.md)
3. [IPC、权限与事件](docs/learning/06-ipc.md) · [对象提交](docs/learning/07-objects.md) · [Shell 事件循环](docs/learning/08-shell-events.md) · [用 LLDB 从 put 跟到 VirtIO](docs/learning/09-virtio-ext4.md)
4. [Linux 配置](board/virt/linux.config) → [inittab](board/virt/overlay/etc/inittab) → [Shell](src/shell.cpp) → [IPC](src/server.cpp) → [Core](src/core.cpp) → [Store](src/store.cpp)
5. [图形与输入](docs/learning/10-living-canvas.md) · [内置媒体](docs/learning/native-media.md) · [画布](src/canvas.cpp) → [光栅器](src/raster.cpp) → [显示与输入设备](src/display.cpp)
6. [场景树与 VU](docs/learning/11-canvas-protocol.md) · [闹钟权限与落盘](docs/learning/12-clock-core.md) · [提问、指向与推演](docs/learning/13-protocol-workbench.md) · [JSON 实验](docs/learning/protocol-cli.md)
7. [工作台入口](src/protocol_main.cpp) → [组件组合](src/protocol_scenes.cpp) → [协议运行时](src/protocol.cpp) → [绘制与命中](src/protocol_ui.cpp)
8. [联网与证书](docs/learning/14-network.md) · [推理与 SSE](docs/learning/15-inference.md) · [工具与场景](docs/learning/16-ai-tools.md) · [小球、双串口与线程](docs/learning/17-ai-shell.md) · [统一上下文服务设计](docs/context-broker.md)
9. [当前已实现的 UI 原子操作](docs/canvas-protocol.md#当前已实现的-ui-原子操作) · [主动绘制与本地切换](docs/learning/18-proactive-canvas.md)
10. [通用组合](docs/learning/19-canvas-composition.md) · [Prefab](docs/learning/20-prefab.md) · [首次真实模型实验](docs/learning/21-deepseek-live.md) · [工具长链](docs/learning/22-tool-chain.md) · [主动绘制与前后对照](docs/learning/23-adaptive-canvas.md)
