# AIOS 研发记录

## 2026-12-27 · 微信联网、独立资料盘与高频拖动

[学习记录 51](learning/51-linux-online.md)给出 x86-64 与 ARM64 的独立联网入口。微信使用自己的网络空间和 64 GiB 按需增长的持久盘。Orbit WA 和已配置的 DeepSeek 复用原通道。临时机验证了微信登录图案、Orbit 真实 HTTPS、关机卸载、资料冷启动和合成凭据握手。真实账户与聊天未测试。

Windows x86-64 Linux 应用入口优先使用 WHPX。画布独立采集输入，按手势合并移动事件。已在 2560 × 1440 回归 Orbit 两种形态、微信、原生 Canvas、WebView 和设置卡片。

## 2026-12-27 · 统一窗口管理、程序坞与 Linux 微信

[学习记录 50](learning/50-linux-apps.md)记录 Windows QEMU 双架构实测。[程序坞](dock.md)按应用归组，按 F7 展开。原生画布、WebView、Orbit、设置和 Linux 顶层共用已显示的窗口顺序。应用菜单在父窗口上方，浮层不会永久缩短工作区。排版和模型上下文共用底部常驻入口几何。

[Linux 实验镜像](linux-apps.md)通过低权限 wlroots 进程接入 Wayland。官方微信 4.1.13.29 在 x86-64、ARM64 均已离线显示并操作网络代理设置，验证最小化、恢复、正常退出与重开。GTK 测试进程暂停期间仍能切换到微信。Xwayland 单独验证了 xeyes。尚未验证真实登录、托盘唤回、聊天、输入法、Mac UTM。

## 2026-12-27 · 开机空地址框与内容卡片恢复

[学习记录 49](learning/49-desktop-restore.md)说明了 Orbit 的开机状态和本机桌面恢复。普通启动在工作区左上角显示空地址框。原生画布、纯展示 WebView 和已有业务对象的视图可以离线恢复。关闭过的卡片、设置面板和网页不重开。测试使用独立对象盘，对照关机前和两次冷启动的画面、时钟走时、计时器修订和实际点击。

## 2026-12-26 · 卡片外框、计算器按键和系统设置

[学习记录 48](learning/48-settings-keypad.md)记录了旧版按键计算器退化为输入框的复现和修复。WebView 采用四角裁剪，右侧窗口控件悬浮，移除顶部白条。计算器新增受检的按键动作，表达式和按等号后的状态由 Core 保存。顶栏 `F6` 和 AI 选择的设置项共用真实系统卡片，深色模式、网格点和减弱动态效果由用户操作。网络状态来自来宾。

[系统应用与 Core 能力全集](capabilities.md)按调用层列出注册名和权限。新增应用、动作或绑定须更新正文和机器索引。运行 `.\AIOS.cmd test-capabilities` 或 `make test-capability-guide` 检查。

## 2026-12-26 · 本机系统服务与通知

[本机服务](local-services.md)把个人对象库扩展到 12 种字段。时区默认东京，可以指定 IANA 名称。日历、提醒和时钟共用时间规则，关机期间的到期记录在启动后安静入列。顶栏 `F4` 查已到期、整月计数和逐日安排，`F5` 可检索、查看、恢复已保存视图和申请删除。日历查询与卡片勾选共用同一条提醒。计算、单位换算和设备采样由来宾处理。

[学习记录 47](learning/47-local-services.md)按测试来源记录结果。ARM64 与 x86-64 WA 临时机使用 DeepSeek 连续创建日程、改期、画已保存的日程与两个时钟、建独立提醒、完成提醒。x86-64 还在卡片已打开时第二次改期，核对同一张卡片上的新时间与数据修订。另一组实测先存联系人并只修改单位，再绑定名片、生成计算器和系统监视卡。关闭云端后[资源读数继续刷新](learning/evidence/47-metrics-2.png)。未读取日常对象盘。模型确认保存与画面可见分开核验。

没有打开日程卡片时也能[追问刚安排的那天](learning/evidence/47-recent-day.png)。在实际生成的两张卡上关闭云端，再操作闹钟开关、[秒表分圈与复位](learning/evidence/47-offline-lap.png)，每次操作都只更新了目标记录。见 [ARM64 跨时区查询](learning/evidence/47-arm-agenda.png)、[关掉模型后的两次分圈](learning/evidence/47-arm-laps.png)和[本机逐日查看](learning/evidence/47-day.png)。 [单圈和累计读数](learning/evidence/47-lap-splits.png)由 Core 分开计算。两种架构的基础版都实际关机，跨过四个到期时刻后从同一临时盘恢复，重复读取只保留四条安静记录。

## 2026-12-26 · AI 自定义 WebView 与本地个人对象

[受检 HTML、CSS、SVG](html-cards.md)进入同一套 Canvas 目录。模型可以直接设计界面、用精确补丁改动布局，系统在每卡独立的离线 WebView 中试绘。整批未通过时返回受控原因和尺寸信息，成功后不重放。[真实推理与来宾截图](learning/44-html-cards.md)包含回锅肉食谱和动态倒计时。

[个人对象服务](system-objects.md)已进入基础和 Orbit 两种镜像。Core 管理备忘录、清单、倒计时和计数器，独立维护数据和视图。`system.personal` 可以在没有 WebView 的情况下创建、查询、追加和修改。删除需单独在本机确认。新建卡片把业务数据放进 `data`，已有对象只绑定字段，重画不改数据。见[无模型、无 WebKit 的跨重启验证](learning/46-personal-core.md)和[首轮真实模型验证](learning/45-system-objects.md)。

后续按[计划](web-cards.md#交付顺序与验收)推进 Orbit 混合界面。对象服务下一阶段要补齐独立新增清单项和调整已存顺序、到期通知与时区。当前发行基线仍是 v0.0.6。

## 2026-12-26 · P1 动态 WebView 卡片与 Orbit 启动布局

[学习记录 43 和来宾截图](learning/43-ai-web-cards.md)记录了 Windows 原生 QEMU 的实现。带 Orbit 的开发镜像已接入 `canvas_web_inspect` 与 `canvas_web_apply`。AI 设计每张卡的内容、尺寸、样式和受检绑定。系统按元素 ID 局部更新，维护独立 WebView、选中对象、滚动和输入。用户点保存后才把声明和勾选写到对象盘。常规 A/B、WA/WB 启动时直接提供日常导航栏，首帧不访问网页。

真实 DeepSeek 在 x86-64 WA 临时机完成中英文测试和最大化后编辑验证。生成菜谱与倒计时，手动勾选、拖动后只放大剩余步骤，再单独关闭菜谱并核对白板清单。x86-64 与 ARM64 使用模拟服务验证工具与输入，另做独立十卡阻塞回归。未使用日常对象盘，未在 Mac UTM 验收。

下一步先做 [Orbit 混合卡片](orbit.md#混合卡片验证)的通用内容槽和受信编辑槽，再接同一浏览会话。继续保留原生控件对照路径。Linux 兼容原型和资源发行验收分别推进，见 [v0.0.7 计划](web-cards.md#交付顺序与验收)。

## 2026-12-26 · P0 统一 Surface 与十卡白板

[实现与证据](learning/42-surface-cards.md)覆盖 Windows 原生 QEMU 的 x86-64 和 ARM64。`.\AIOS.cmd test-cards all` 两端均通过双表面传输、合成和输入回归。Orbit 两轮最大化还原后，十张卡各点四次，40/40 通过。时钟阻塞 12 秒时其他九张卡 36/36 通过。验证了格点拖动、缩放保留状态、键盘焦点、跨卡释放、关闭回收与新实例。修正时钟定时重建按钮文字导致的长按失效。常规 Orbit C 路径也用两种架构的临时镜像完成离线导航、沙箱与新会话回归。

`.\AIOS.cmd run-cards` 启动离线试用机。未更换日常镜像，未向模型提供脚本执行能力。Mac UTM 尚未实测。

## 2026-12-23 · 十卡离线验证与下一版计划

[十卡实验](learning/41-webviews.md)在 x86-64 临时机观测到十个 Web 内容进程，十卡就绪时 PSS 合计约 1.05 GiB。正常点击 40/40 有反馈，单卡 JS 阻塞期间其他九卡 36/36 有反馈。[v0.0.7 计划](web-cards.md)将验证完整白板集成、独立尺寸声明、按需调整窗口、AI 局部编辑和 Linux 原生窗口兼容。当前日常入口未改变。

补充[应用分工](application-framework.md#下一版的应用分工)和[统一显示契约](app-surface.md#统一显示契约)。计划先验证单卡多表面的合成与输入，再用 [Orbit](orbit.md#混合卡片验证) 验证工具栏重排时网页会话和草稿保留。十卡实验仅覆盖独立 WebView，尚未验证上述组合或原生 Wayland 窗口。

## 2026-12-22 · 白板动效与 Orbit 直接关闭

[学习记录 40](learning/40-board-motion.md)附真实模型截图、工具目录和逐帧样例。标题栏 × 与 AI 关闭都直接结束临时会话。空地址框保留在原窗口左上角。白板统一处理对象出入场，按实际时间推进，在完整帧写入后更新命中和模型回执。

Windows 原生 x86-64 与 ARM64 通过基础版回归、WA/WB 模拟工具、键鼠和离线 A 模式像素采样。真实 DeepSeek 在独立 x86-64 WA 中对 `close orbit` 调用一次窗口工具，食谱未动。宿主断言覆盖三种比例和首尾像素。Mac UTM 和宿主实机帧率未测。

## 2026-12-22 · 白板对象与应用窗口操作

[学习记录 39](learning/39-window-actions.md)给出系统工具定义、确认和取消的实测截图。默认 MCP 为当前白板对象按能力提供引用。`canvas_window` 可操作应用外框及小地址框，`canvas_layout` 编排内部控件。该版关闭活动应用走原有确认和收起流程，按实际显示状态回报。现行 [Orbit 关闭流程](learning/40-board-motion.md)已去掉确认框。普通卡片不再因被拖动、固定、遮挡或由本地创建就失去操作入口。自动排版仍保留用户位置。

x86-64 WA 真实 DeepSeek 验证 `close orbit` 取消及确认、`remove the recipe` 定向关闭固定食谱。修复等待确认后过早采集对话框帧的问题。过长的内部布局优先省略可选声明，保留可操作的窗口清单。ARM64 真实模型和 Mac UTM 未测。

## 2026-12-22 · 修复白板窗口关闭与答复核验

[学习记录 38](learning/38-selective-close.md)包含旧版拒绝、修复后连续两次输入 `close the clock` 的截图及复现步骤。修复同一题只读操作后引用失效、展开待答面板阻断写操作、JST 动态时钟角色误判。可修正的目标错误限定一次，整批检查后提交。正常收尾与补写答复均携带本题关闭结果，明确区分本次关闭与操作后剩余的窗口。

Windows 原生 Zig 重建两架构的基础和 Orbit 镜像。基础版 `.\AIOS.cmd test all` 和 x86-64 旧分阶段批量关闭对照通过。MCP 测试覆盖双架构 WA/WB，另加键鼠、像素和重写回执检查。x86-64 WA 真实 DeepSeek 首次仅关闭时钟，第二次零工具、零提交，网页加载后的独立关闭测试也保留原页面。首次以模型代开网页的准备步骤出现过 `unexpected_tools`，该导航问题单独记录。

## 2026-12-22 · P0 系统与应用 MCP，Canvas 优先

[学习记录 37](learning/37-mcp.md)给出系统与应用的工具导出、两组真实模型截图和复现实验。普通提问首轮可以同时发现当前可用的系统、画布和 Orbit 能力。`canvas_inspect` 提供目标选择和草稿试排，写入后按新帧复核。拖动保护位置，遮挡和失效引用不签发错误编辑许可。模型可以在同一题中读取应用布局并创建白板视图。保留旧分类流程供对照回归。

Windows 原生构建两架构的基础和 Orbit 镜像。模拟 HTTPS 覆盖 WA/WB 的跨工具调用、试排与失败修正、作用域、批次、拖动、撤权与导航目标校验。x86-64 WA 真实 DeepSeek 完成阅读布局、时钟、食谱创建、改标题和移除。出现过参数错误与回复格式错误，修正与收尾均未重复提交。ARM64 真实模型与 Mac UTM 未测。

## 2026-12-22 · 全屏白板、Orbit 三种预制件和视图关闭

[学习记录 36](learning/36-workspace.md)包含操作图、截图、调试入口和时钟日历共用时间服务的提案。工作区、模型提示及工具边界改按实际分辨率生成。最大化保留全宽系统顶栏。普通卡片悬停或选中可关，拖过的视图同样支持。Orbit 最小化保留状态，确认关闭后清理进程，缩成可拖动的空地址框。上次布局未绑定时，首次手动打开使用日常版。

在 Windows 原生 QEMU 双架构完成各模式分项验收。A 的 3840×2160 离线站实测 WebKit 共享帧为 3818×1784，B 的 1366×768 覆盖了非对齐截图行距。WA、WB、公网 W、离线 C 和 WA 外置实验使用独立临时盘。C 的页面、输入、沙箱和回收，以及 H.264 暂停恢复和 AAC 440 Hz 虚拟输出均单独验证。未实测 Mac UTM 或实体扬声器。

用户长期授权下使用两轮独立的 x86-64 WA 空白测试机验证 DeepSeek。首轮模型可选择嵌入式导航行，日常版上下留白太多。补充完整声明提示后，第二轮明确要求三字段布局，`daily`、`compact`、`reading` 各自一次提交，未触发导航、布局反馈或本地回答。其后修订的关闭等待、卡片命中和回答预览使用本机测试。已在 x86-64 临时 A 来宾模拟 WebKit 先行退出，复核系统可确认关闭、收缩到地址框并重新加载页面。实际网站和真实模型测试分开进行。凭据在测试结束前清除。

## 2026-12-22 · 原生应用目录和共享 Canvas

[学习记录 35](learning/35-native-canvas.md) 和[当前架构图](agent-architecture.md)覆盖 A、B、C 的入口、预制混排、条件交互、输入与撤权。Orbit 专用绘制文件已移除。独立的图库和计数器在无 Orbit 链接的宿主测试中复用同一套实现。

## 2026-12-22 · Orbit 窗内自由组合与导航前校验

常规 A/WA 现在能由模型提交页面、输入框、按钮及装饰的局部场景，也可直接使用普通或紧凑的导航预制件。原生应用设计只完成单标签子集。几何与样式校验已共享，专用入口、端口和编辑器的差距见[实现和验收记录](learning/34-orbit-viewport.md)与[当前架构](agent-architecture.md)。

Windows 原生 Zig 编译的 `test-scene`、`test-controls`、`test-intent`、`test-agent`、`test-context`、`test-planning`、`test-result` 均通过。启动工具 34 项单测、`.\AIOS.cmd test all`、x86-64 与 ARM64 临时 WA 模拟回归通过，覆盖原有白板编辑、批量关闭、时钟、菜谱与新布局流程。两架构 `.\AIOS.cmd orbit-test all` 的 C 模式离线网页与沙箱测试通过。独立 x86-64 WA 的真实 DeepSeek Flash 三轮布局均成功显示，最后一次触发一轮自动修正，零网页导航。未操作日常对象盘。Mac UTM 与 ARM64 真实模型调用未复测。

## 2026-12-22 · 画布试排、后台改稿与 DeepSeek 高强度推理

在临时 x86-64 WA 来宾用真实 DeepSeek Flash 复现 `show me a recipe of huiguorou in chinese`。一次失败样本收到两次 `invalid_request` 和一次 `size_limit`，HTTP 200、画布零提交。此前默认请求裁掉了候选空位和剩余预算，排版器在宽版超出面积时跳过窄列，界面又用统一回执遮住了回答。其他样本也出现过模型初始选择纯文字的情况。

现在决策和自动排版阶段都能读到已授权白板的 `board.fit`。选取同一矩形的可用宽高，估算标题、正文行数和汉字容量。模型可用 `canvas_inspect` 的 `draft` 只读试排，检查每项的真实换行高度。引擎用源节点重新测量候选窄列，不放宽总面积、最小字号、交互或写入检查。原生字体回归覆盖 8、8.5、16 像素每 VU。原宽 72×53 VU 的测试卡可重排为 Orbit 右侧的 38×56 VU。

合法性检查失败时，系统把可修正错误、字段、尺寸和剩余次数反馈给模型。一次原始尝试加最多三次改稿，写入前重查权限和版本。原决定、原目标和 120 秒总时限继续有效。不能自动突破保护或重试已成功的操作。普通新卡片仍未提交时，独立请求模型给出正文，不复用未经核实的成功声明。参考[当前架构](agent-architecture.md)与[Windows 诊断](learning/33-windows-cross.md)。

最终版本在独立临时 x86-64 WA 来宾实测原句四次，1280×800 和 1920×1080 各两次。官方接口显式请求 `thinking=enabled` 和 `reasoning_effort=high`。四次各有 1–3 次只读试排，均为首次正式提交成功、零拦截、显示核验通过。每题结束清除测试机凭据。真实样本无法保证每种输入、视口和模型输出都能一次成功。

x86-64 和 ARM64 临时 WA 来宾使用模拟 HTTPS 验证中文草稿、字段错误、尺寸超限、中途放弃、后台改稿后第三版成功、上限耗尽后无工具正文、伪造收尾和实际像素。两架构均通过基础启动与协议测试。Windows 启动器 34 项、原生决策、排版、上下文、结果核验、流式推理及重试边界测试通过。未运行 Mac UTM，ARM64 使用模拟模型。

## 2026-12-22 · 模型选择动作、按需检索和执行校验

[当前架构与故障定位](agent-architecture.md) 分别画出实际运行进程、每题调用顺序和仍可能出错的位置。Windows 正式自适应会话统一先向模型请求结构化决策。模型可以先检索获准的能力说明、可见窗口结构和当前任务回执。原生修改、整组关闭、浏览控件和导航都受当轮权限约束。独立白板额度为 8192 字节。旧版兼容实验仍单独保留。

测试期间遇到过格式不合法、关闭后模型继续返回工具标记、时钟参数无效且模型连续尝试的问题。现在给出允许的决策形状，允许受限的格式修正，收尾损坏时可在无工具的请求中补写说明。绘制请求有实际协议样例，同一题连续画布提交尝试受到限制。场景写入与模型回答单独核验。

本机 x86-64 / ARM64 均完成基础镜像启动、临时盘与联网检查。WA 模拟 HTTPS 在每种架构检查 142 次请求，含 55 次决策和 87 次执行。覆盖非中文指令、检索、撤权、伪造批次、旧编号、同一帧内合法但未选中的节点、收尾纠错和帧缓冲检查。另在每个架构用 49 次模拟请求复测长工具链、死循环拦截、取消和防重放。Windows 启动器 34 项测试，以及原生 C++ 决策、检索、任务、授权、排版、像素和结果核验通过。

最终 x86-64 WA 临时机使用真实 DeepSeek Flash 与合成数据验收。检索一次后模型正确返回 7 个开关，没有提交。键盘输入 `remove the recipe` 能从空白 Orbit 与 Memo 旁移除“青椒肉丝”。调换顺序改为“西红柿炒鸡蛋”后也能移除。重复原句时只读检查，场景修订仍为 2。另测拖动后原地改 hi 为 yo，核对实际文字像素。关闭 hi 卡片、批量关闭两个时钟、绘制走时的时钟也分别验证。所有临时机结束前清除会话凭据。未运行 Mac UTM 或本地推理。上述为真实采样，尚不能保证所有表述都能被正确理解。

## 2026-12-22 · 模型按描述关闭白板窗口（旧版 9848d80）

旧版 `a58afe8` 的 Windows x86-64 WA 来宾复现了 `remove the recipe` 的拒绝。模拟云端先创建带七个本地开关的“青椒肉丝”和 Memo，点击开关后通过键盘输入原句。请求里菜谱可见且被选中，本机将 recipe 和标题逐字比较，匹配失败后没有提供关闭工具。

现在精确匹配和整组操作保留原来的授权范围。单个窗口的描述可由模型结合公开标题和类型跨语言判断。来宾对齐收起输入栏后的画面、白板摘要与候选引用，只接受一个有效目标。语义选择不能用空参数、并行工具调用或多余的引用。重复已完成的单数指令时，若白板修订未变且没有新的精确目标，模型仍收到请求，其他窗口不会获得关闭授权。见[上下文与执行边界](context-engine.md#位置与分工)。

真实 DeepSeek Flash 验收使用独立的 Windows x86-64 QEMU WA 临时机、1920 × 1080、空白 Orbit 和合成卡片。点开最后一个开关，核对七个开关已开启，再点空白处取消选中，键盘输入 `remove the recipe`。“青椒肉丝”消失，Memo 和 Orbit 像素保持。另一次连续按键测试只读到一条重复的成功状态，未能凭这条状态确认第二轮结果。因此后续改用独立串口提交第二问，直接检查剩余实例、修订和画面。

最终镜像调换创建顺序，将菜名改为“西红柿炒鸡蛋”。首次提问经过两次 HTTPS 请求，一次工具调用和一次提交，`dismissed_count=1 dismissal=verified`。重复原句时一次 HTTPS 请求，零工具调用，零提交，场景修订保持 2。两轮均为 `local_receipt=0`。核对 `cloud=off key=missing` 后正常关机。没有访问日常虚拟机或个人对象盘。真实模型的语义判断仍可能出错，可点选后明确指代。未在 Mac 或 UTM 上实测。

Windows x86-64 和 ARM64 均通过基础版启动、画布协议及 WA 模拟 HTTPS 回归。每种架构 82 次模拟请求，包含新增的 14 次菜谱回归，覆盖空画布、否定、伪造编号、单次多选、过期引用、开关交互、键盘输入及重复请求。两种架构的基础版和 Orbit 开发包均已核对镜像版本、说明和 SHA-256。复测见 [Windows 指南](learning/33-windows-cross.md#拖动后核对白板上的窗口)。

## 2026-12-22 · 拖动后原地编辑和点选窗口

在 `61ee117`，白板清单能看见用户拖过的卡片，但检查工具不给出可编辑编号，关闭授权也不认识没有标题的独立短文本。于是模型知道窗口存在，却无法改字或关闭。现在会话先等待输入栏收起后的画面写出，再用同一帧确定可编辑目标、文字指代和关闭范围。拖动保留外框，未固定的原生 AI 窗口仍可跨任务修改文字、样式和图形。点击空白处或切换到 Orbit 会清除旧选择。见[上下文契约](context-engine.md#位置与分工)。

渲染层记录实际画出的节点。公开标题资格在创建时确定，单改字体不会将正文变成可共享标题。时钟读数可以改样式并继续走时。两张窗口已重叠时，仍可原地编辑第三张。并行内容更新支持合并，过期编号、字段冲突和不合规的几何变化均不能造成部分提交。见[自适应会话](canvas-0.2-runtime.md#自适应会话)。

用户授权的两次 DeepSeek Flash 验收分别使用独立的 Windows x86-64 QEMU WA 临时机，分辨率 1920 × 1080，画布上有空白 Orbit、走时时钟和已拖动的测试卡片。`change hi to yo` 经过 3 次 HTTPS 请求、2 次工具调用、1 次提交，修订由 3 到 4。原卡片编号和外框保持，卡片像素与预先绘制的 yo 一致。`remove that hi` 经过 2 次 HTTPS 请求、1 次工具调用、1 次提交，修订由 2 到 3，`dismissed_count=1 dismissal=verified`。两次均为 `local_receipt=0`，时钟与 Orbit 保留。核对 `cloud=off key=missing` 后正常关机，未操作日常对象盘。后续焦点、标题、重叠和走时样式修订使用本地测试验证。

Windows 上的 x86-64 与 ARM64 临时来宾通过基础启动、离线 Orbit C 和 WA 模拟 HTTPS 回归。每种架构的完整用例共 68 次模拟请求，含原有 54 次与编辑交互的 14 次。相同的 `remove it` 在点击 Orbit 后没有关闭授权，重新单击卡片后只获得这张卡片的授权。模拟服务不调用工具时保持零提交。实际按键输入 `remove that hi` 后核对了输入栏下方的卡片像素和走时时钟。Windows Zig 还覆盖了 8、8.5 和 16 像素每 VU 的试绘与回滚。

在 x86-64 WHPX、6 个虚拟处理器、8192 MiB、1920 × 1080 下，离线 A 模式输入栏和 C 模式地址栏各 4 轮单键至可见像素中位数为 27.5 和 27 毫秒。采样包含 QMP 截屏，不含物理输入和显示器延迟。连打、退格、非整数缩放拖动和移动后的地址栏输入通过。两种架构的基础版与 Orbit 包均核对过镜像版本、说明和 SHA-256。复测见[Windows 指南](learning/33-windows-cross.md#拖动后核对白板上的窗口)。本次未在 Mac 或 UTM 上实测。

## 2026-12-22 · 模型批量关闭和新建白板窗口

`ba29a8b` 的白板摘要能列出两个时钟，但移除授权只接受唯一标题，还排除了 `all`。因此 `remove all clocks` 没有可调用的关闭工具。现在明确的整组指令可以跨任务关闭符合条件的原生 AI 窗口，包括用户拖过的窗口。来宾复核全部目标，保留固定窗口、Orbit 和持久对象。见[上下文契约](context-engine.md#位置与分工)。

模型可用 `targets` 数组批量关闭，也可以在 `ops` 数组里提交多个新根。同一响应中兼容的并行调用合并执行，按各自调用 ID 返回同一事务的结果。新建按顺序避让和试绘，不保证能找到所有可行摆法。见[自适应会话](canvas-0.2-runtime.md#自适应会话)。

用户授权的真实验收在 Windows 的独立 x86-64 QEMU WA 来宾完成。1920 × 1080、DeepSeek Flash、空白 Orbit、测试卡片和两个走时时钟，先用鼠标拖动其中一个。提交一次 `remove all clocks`，包含两次 HTTPS 请求、一次工具调用和一次场景提交，修订从 2 到 3。`dismissed_count=2 dismissal=verified local_receipt=0`。两个时钟的标题区域恢复为空白，卡片像素不变，Orbit 零导航。核对 `cloud=off key=missing` 后正常关机。未操作日常对象盘。

Windows Zig 的原生测试覆盖同名与数量、临时引用、防重放、八根新建、整组撤销、失败回滚、布局和走时证据。x86-64 与 ARM64 的 Linux 6.18.69 临时来宾均通过基础版启动和 WA 本机模拟 HTTPS 回归。每种架构含原有 42 次请求及新增 12 次批处理请求，覆盖否定、伪造末项、拒绝后拖动、逆序关闭、重复提问、并行关闭和并行新建。两个架构的基础版、Orbit 开发包均已核对镜像版本及 SHA-256。复测命令见[Windows 指南](learning/33-windows-cross.md#拖动后核对白板上的窗口)。本次未在 Mac 或 UTM 上实测。

## 2026-12-22 · 自定义绘图的时间源、试绘和参数恢复

在 `aa9f372` 以模拟模型复现了 `show me a clock` 的误报。普通正文和固定数字都能被判成已显示。现在[试绘和写帧](result-verification.md#2026-12-22--自定义绘图怎样通过验收)共享可观测的目标条件。自适应布局会避开回答预览，必要时按 Orbit 旁的连续空位重测。模型仍使用通用图元和时间源设计视图。

用户分别授权在两个独立的 x86-64 WA 临时来宾里向 DeepSeek Flash 提交原句一次。第一次末次诊断为 `args_json`，四次请求，零次提交。加入[参数恢复](learning/24-stream-recovery.md#绘图参数损坏时的续问)并明确时间绑定说明后，第二次共七次请求，三次绘图尝试，一次提交，得到 `shown/verified` 和云端答复。两帧读数为 12:39:09 和 12:39:10 JST。该轮 `resumed=0`，走的是普通工具路径。两次均保持 Orbit 零导航，结束后核对 `cloud=off key=missing` 并关机。

结构化参数恢复和提交后缺少终止标记由本机 HTTPS 服务分别注入，Windows x86-64 和 ARM64 的临时 WA 来宾均核对一次提交、三帧数字变化、浏览器保持和不重放。实测后补充了礼貌词和同轴指针检查。最终镜像另用模拟模型提交由 `tools/analog.json` 拆出的图元、秒针开关和复位按钮。两种架构断开云端后均可继续走时、隐藏秒针并复位。没有操作用户对象盘或 Mac 日常机。

## 2026-12-22 · Orbit 地址栏和按钮的独立重排

在 `efe8727` 的 WA 初始窗口用键盘输入 `change the layout` 复现了问题。Orbit 只检查了浏览器或工具栏的明确指代，普通画布又把 `change the` 当作必须完成的画布编辑。模拟模型两次都提出澄清问题，结果核验因没有原生画布提交而覆盖了追问。

现在常规 A/B 和 WA/WB 的纯控件重排只向模型提供一次 `orbit_layout`。模型可以直接追问，也可以根据当前工具栏状态选取新的排列。系统检查交互、文档版本和授权，禁止夹带导航。下一轮请求使用更新后的工具栏状态和实际写帧证据。显式导航和外置控件实验仍使用各自原有的接口。见[操作与调试](learning/33-windows-cross.md#在-windows-使用-orbit)。

Windows x86-64 和 ARM64 各通过原有 27 次本机 HTTPS 请求及 7 次新请求。新增场景覆盖原句追问、首次在底部安装、换到左侧及拒绝夹带导航。核对了地址栏实际像素、浏览器外框、白板对象、导航计数与文档版本。使用临时盘和模拟服务，未调用真实 DeepSeek 或操作 Mac 日常机。

## 2026-12-22 · 统一模型问答和每轮白板清单

旧版会按措辞在本机规则与云端之间分流。`what is on whiteboard` 进入云端时没有完整窗口清单，模型可能因可编辑节点为空而漏报 Orbit。现在正常提问和重复提问都经过模型。未连接模型时保留输入草稿，仅显示连接提示。取消了白板、时钟、旧工作台的本机规则问答和串口 `ai local`。窗口控制、权限、写帧核验和系统状态仍由本机负责。

每轮普通模型请求默认附带 `board.windows`。可见、可编辑和允许移除分别判定。仅提及 Orbit 不会启动浏览器布局规划。用户明确要求移除单个未固定的原生 AI 窗口时，模型可以调用当轮的 `canvas_dismiss`，下一轮收到新帧的核验结果后作答。K 可增加任务和布局信息，亦可撤销共享。详见[白板窗口和复测](learning/33-windows-cross.md#拖动后核对白板上的窗口)。

Windows x86-64 和 ARM64 的 WA 临时来宾各通过 9 次通用上下文和 18 次白板相关的本机 HTTPS 请求检查，覆盖重复提问、拖动、收起、恢复、正文过滤、关闭授权、仅回复文字、实际移除和撤权。另用 x86-64 无网临时来宾检查图形键盘输入与模拟推理线程。未调用真实 DeepSeek，未操作用户对象盘或 Mac 日常机。

## 2026-12-22 · 早期本机移除方案（已由统一模型问答取代）

用图形键盘和串口在旧镜像复现了 `remove memo` 无法移除手动摆放窗口的问题。原生对象仍在画面中，模型可编辑的节点列表已为空。现在提交问题时先核对显示版本和标题，再选任务与授权范围。每次自适应请求发送前重新生成摘要。工具提交后等待新帧，持续失配时隐藏布局细节并停用画布工具。明确移除单个窗口由本机执行，写帧和命中区核验通过后再显示本地回执。见[上下文机制](context-engine.md)和[使用与复测](learning/33-windows-cross.md#拖动后核对白板上的窗口)。

Windows 的 x86-64 与 ARM64 临时来宾均通过基础版启动、持久化、离线 Orbit 同屏拖动和移除测试。`tools/cross/context_test.py all` 在两种架构的 WA 模式各核对 12 次发往本机 HTTPS 测试服务的请求，包括同题工具后续轮次、手动摆放、错选、授权到期和撤销。云端开关打开时，移除及重复移除未增加请求。另用 x86-64 无网临时来宾验证工作线程等待新帧、500 毫秒超时、在途失帧和取消。未访问用户对象盘、真实 DeepSeek 或 Mac 日常机。

## 2026-12-21 · 按名称识别手动摆放的原生对象

在前一版复现了 Clock、Memos 先后拖动后均可见、可编辑列表为空、本机清单只能称其为普通窗口的问题。现由成功显示的帧提供原生标题和独立短标签的本地引用，按实际名称查询与编辑权限分开。详见[识别与回归](learning/33-windows-cross.md#拖动后核对白板上的窗口)。

Windows 的 x86-64 和 ARM64 临时来宾均验证先拖 Memos、再拖 Clock，切换选择后仍能查到 Memos 新位置。另在 x86-64 上验证普通无样式短标签、同名匹配、单题授权失效和任务隔离。模型请求发送前的断言使用离线进程，未调用真实 DeepSeek，未操作日常来宾。

## 2026-12-21 · 白板拖动与窗口识别

修复原生容器拖出旧命中区后漏选，以及 Orbit 只参与避让、普通对话缺少窗口状态的问题。原生容器保留手动摆放保护。Orbit 在窗口成功显示后报告外框。授权范围和复测方法见[窗口检查](learning/33-windows-cross.md#拖动后核对白板上的窗口)。

在 Windows 临时盘复现了另一处输入故障。1920×1080 下，Orbit 外框从 1263 × 777 变为 1264 × 778 像素，原实现在拖动后未同步客户区尺寸，点击失效。修复后在 x86-64 和 ARM64 的离线 C 来宾中，移动、收起和恢复后的窗口坐标与实际边框一致，点击按钮能改变页面内容，导航次数保持为 1。另在 x86-64 临时来宾验证原生窗口从 (8, 15) 移到 (80, 45) 后选中原根，取消和固定保护生效。

使用无盘无网的 x86-64 断言程序直接检查 Core 和会话发送前的投影。A/B/WA/WB 的共享、未共享、写帧失败及恢复符合预期，C/W 和模式不匹配不提供浏览器投影。该实验不调用云端推理。未在 Mac UTM 复测。

## 2026-12-21 · Windows 键盘和鼠标响应

在 `a118011` 的 Windows x86-64 Orbit 上复现键入排队。原配置运行 TCG，按键松开时会重复呈现整屏，Orbit 还在客户程序的新帧到达之前重复合成旧内容。改为日常启动优先 WHPX，ARM64 继续用 TCG。两架构都减少重复呈现，合并相邻草稿编辑的绘制。详见[实验方法](learning/33-windows-cross.md#输入响应和硬件加速)。

临时空盘，QEMU 11.2.0、Linux 6.18.69-0-virt、1920×1080、6 vCPU、8 GiB，离线 A 画布及 C 地址栏。每次输入 11 个字符，相邻发送约 12 ms，以下为四轮中位数，从 QMP 发首个按键到读回整串对应像素。包含输入发送时间和采样开销，不含 GTK 或实体显示器。此前版本用同一组按键及像素区域采集，正式脚本增加了退格及点击验收。

| 环境 | 画布 | 地址栏 |
| --- | --- | --- |
| x86-64 原版本 TCG | 819.5 ms | 1046.5 ms |
| x86-64 仅更新输入处理，TCG | 242 ms | 未单测 |
| x86-64 新版本 WHPX | 163.5 ms | 167 ms |
| ARM64 新版本 TCG | 186.5 ms | 253.5 ms |

WHPX 画布单键 33.5 ms，点击展开 32 ms，地址栏单键 29 ms。两架构均通过快速输入与逐字像素比对、退格和关闭，基础回归、浏览器隔离站交互、随机凭据握手和 34 项宿主单测通过。x86-64 WHPX 另通过 H.264 播放及 AAC 虚拟音轨。没有向模型发问题，未在 Mac UTM 复测。

WHPX 配合 `max` CPU 时出现内核 CPA W^X 提示，采用标准 `qemu64,-svm` 后本轮未再出现。仍有一次 `Ignoring request for interrupt vector 0` 启动警告，未定位内部原因。上述测试均能正常启动与关机。未更改 Windows 功能或引导配置。

## 2026-12-21 · Windows 本机虚拟机资源

Windows 启动器新增[本机资源设置](learning/33-windows-cross.md#给本机分配虚拟核心和内存)。本机基础版从 2 vCPU、1 GiB 调至 4 vCPU、4 GiB，Orbit 从 2 vCPU、3 GiB 调至 6 vCPU、8 GiB。已在原生 QEMU 11.2.0 TCG 的 x86-64 与 ARM64 临时来宾中分别核对 QMP 的处理器线程和分配内存、Linux 在线核心和可用总内存。四组均正常显示并关机，两个 Orbit 来宾均能打开隔离站点。Windows 启动器 33 项单测通过。资源分配量不代表应用吞吐量，同步到其他机器时按当地硬件另行配置。

## 2026-12-21 · Windows 双架构 Orbit

在 `147cb53` 基础上，Windows 原生 Zig 0.14.1、QEMU 11.2.0 TCG、Linux 6.18.69-0-virt、WPE WebKit 2.54.5-1。新增 [x86-64](../AIOS-Orbit.cmd) 和 [ARM64](../AIOS-Orbit-ARM64.cmd) 手动浏览入口。已配置云端的日常入口优先使用 WA。各架构与浏览模式独立保存对象盘。见[编译与使用](learning/33-windows-cross.md#在-windows-使用-orbit)。

- `.\AIOS.cmd orbit-build all`、`.\AIOS.cmd orbit-release all` 和基础版 `.\AIOS.cmd test all` 均通过。镜像摘要前缀为 x86-64 `9a37ec1f` 和 ARM64 `676ce275`。两份 Orbit ZIP 分别校验摘要、文件白名单，解压后用包内启动器在临时目录启动 W，保留 DirectSound 并关闭宿主图形窗口输出。未带入已有对象盘、截图和凭据。
- C 通过测试页、脚本、键盘、后退、滚动、收起恢复、关闭后进程和文件描述符归零、重开无历史。核对网页进程 UID 1002、Seccomp 2、NoNewPrivs、PID 与网络隔离。另在 1920×1080 启用宿主指针标记，用虚拟平板点击按钮并验证实际网页颜色。首个 WebKit 帧可能仍为空白，待绘制稳定后确认内容。
- 媒体首轮漏掉 GStreamer 的 coreelements 与 coretracers，点击播放报错。补齐后两种架构实测 MP4 H.264/AAC 与 WebM VP9/Opus，播放、暂停静止、恢复、单窗口跳转及无重复导航通过。VirtIO Sound 录制的双声道 48 kHz 测试输出均检出持续 440 Hz 信号。未测实体扬声器听感。
- `tools/cross/orbit_public_test.py all --mode all` 对应的六种组合通过。W 真实访问 example.org 和 www.kernel.org，检查两个文档、可见像素、历史、拒绝回环和关闭重开。WA/WB 无密钥时未绑定、没有导航并拒绝代点后退。A、B 和 WA 外置实验核对启动状态。没有用固定布局代替模型验证。
- 宿主 31 项单测通过。`tools/cross/test_deepseek_vm.py --orbit WA` 和 `--orbit WB` 分别用两种架构、临时盘及随机测试值，确认握手、未自动导航、Flash 及 `ai off` 清除。未使用用户密钥，未调用真实模型。未在 Mac 重新执行 UTM、Lima 和 Makefile 回归。
- 快速关机时，x86-64 在串口与电源按钮两条路径均偶发 QEMU 退出码 `0xc0000008`，日志停在系统请求关机后。ARM64 的一次 A 模式测试也未收到完整结束行，重试通过。Windows Orbit 改用 `ioeventfd=off` 后，x86-64 的 7 次电源按钮和 4 次串口快速关机均有完整结束行且退出码为 0。保留 TCG 多线程。该结果是本机复测记录，尚未定位 QEMU 内部触发条件。

## 2026-12-21 · Windows 一键启用 DeepSeek Flash

在 `59751e0` 的双目标环境中，用户选择优先速度和费用，沿用 [DeepSeek 官方接口](https://api-docs.deepseek.com/zh-cn/) 的 `deepseek-flash`，当前对应 V4.1 Flash。首次双击 `AIOS-DeepSeek.cmd` 在本机配置。以后双击 `AIOS.cmd` 自动启用云端，显式 `.\AIOS.cmd run` 保持离线。详见[配置与关闭](learning/33-windows-cross.md#一键连接-deepseek-flash)。

- Windows 原生 Zig 重编译 x86-64 和 ARM64，QEMU 11.2.0 TCG、Linux 6.18.69-0-virt。两架构的 `.\AIOS.cmd test` 通过，普通联网仍为 `cloud=off key=missing`。宿主 26 项单测通过，覆盖 DPAPI、启动选择、模拟 HTTPS 响应、错误处理和一次性传递。
- `tools/cross/test_deepseek_vm.py` 用随机测试值和临时盘验证两套系统均收到网络地址并报告 `cloud=on key=loaded model=deepseek-flash`，执行 `ai off` 后保持关闭。两个 ZIP 核对哈希后分别解压，用隔离的测试目录验证 `vm.py --deepseek`、独立配置和画布关机。未读用户密钥、发送问题或复测 Mac UTM。
- 初次按固定端口编号查找失败，本机分配到 `vport3p1`。改为按名称识别唯一设备。逐字节到达时只读一个包会超时，改为有上限地连续读取。最长 256 字节的测试值一次写入仍可能填满接收队列，改为分段发送。正常关机后测试串口偶尔被 Windows 重置，测试仅在已核对关机和退出码后容忍此情况。另有一次 x86 关机后退出码非零，随后两次同架构及解压包复测正常，未定位该次原因。
- 不带凭据查询官方 `/models` 时宿主默认连接在 TLS 握手中被重置，IPv4 在证书校验后收到 HTTP 401。仅在发送 HTTP 请求前遇到连接重置或超时时尝试 IPv4。真实账户的模型权限、余额和回答尚未验证。

## 2026-12-21 · Windows 指针与点击响应

在 `d7c717b` 的 Windows 版本上，1920×1080 来宾的每条移动报告都会触发重绘和约 7.9 MiB 的整帧写入。QMP 三处静止落点均无像素偏差，连续移动时画面落后于新的鼠标位置。改为由 Windows 显示指针，合并相邻的移动报告，并按命中区域变化更新悬停。见[操作和原理](learning/33-windows-cross.md#鼠标跟手与点击定位)。

- 原生 Zig 重编译了两套来宾。Windows QEMU 11.2.0 TCG、Linux 6.18.69-0-virt、1920×1080、离线临时盘。QMP 每次连续发 40 次移动后点击输入球，按松开到截图中出现输入框计时，三次中位数从 x86-64 的 1854 ms 降到 144 ms，更新后的 ARM64 为 96 ms。这是自动化截图采样的耗时，包含渲染和采样延迟。输入球四个方向相邻 1 像素的内外悬停边界均通过。
- Windows 125% 缩放，向独立 GTK 测试窗口投递鼠标消息。1707×950 客户区的帮助、输入球和快速移动后点击通过，最大化时输入球和快速点击也通过。一次普通窗口测试没有打开输入框，加入 QEMU 事件跟踪后连续两次通过，未确定那次漏点的原因。早期两次图形探测在 x86 定时器自检时停止，临时诊断用过 `no_timer_check`。延后测试端 QMP 握手到来宾就绪后，使用原有内核参数完成复测。启动器未加入跳过自检的参数。
- 9 项启动参数与设置测试、两架构的 `.\AIOS.cmd test` 默认和 1920×1080 临时盘回归、`.\AIOS.cmd check-debug all` 均通过。回归用 QMP 在无窗口的 Canvas 0.2 模拟宿主指针，核验空白处无第二个箭头、悬停反馈、快速移动后输入和 Esc。保留协议工作台的来宾指针路径。未在本机复跑 Mac UTM、Orbit 或云端模型。

## 2026-12-21 · QEMU 来宾分辨率

基于 `a50c3c6` 的 Windows 双架构开发环境，复用已校验的 Linux 6.18.69-0-virt 镜像。启动器和调试器现可设置来宾分辨率，默认保留 1280×800。操作与显示路径见[记录 33](learning/33-windows-cross.md#设置分辨率)。

- Windows 原生 QEMU 11.2.0 TCG 的 15 组架构与尺寸组合均从串口读回请求值。两种架构的默认回归以及 `.\AIOS.cmd test x86_64 --resolution 1920x1080`、`.\AIOS.cmd test aarch64 --resolution 1024x768` 通过。每组使用临时盘验证离线画布、协议工作台冷启动和独立 DHCP 启动。
- Canvas 0.2 在 x86-64 的 800×600 和 ARM64 的 3840×2160 下也通过实际截图尺寸、指针打开输入框、Esc 收起和离线时钟验证。旧版画布分别以 1600×900 和 1366×768 启动。自定义尺寸的两套 Core 都命中 GDB 的 `main` 断点。
- `.\.cache\win\python\python.exe -B -X utf8 tools/cross/test_resolution.py` 的 8 项测试通过。重新打包后校验两份 ZIP 的 SHA-256，分别解压到临时目录，验证保存、读取、重置和实际启动。x86-64 超宽屏 3440×1440 与 ARM64 竖屏 1080×1920 的画布输入均通过。验证采用无窗口 QEMU 和 QMP，未在 Mac 或 UTM 上复测，也未调用云端模型。

## 2026-12-21 · Windows 双架构开发包

Windows x64 主机使用 Zig 0.14.1 交叉编译相同源码的 Core、Shell、Canvas 和 Protocol。使用原生 QEMU 11.2.0 的 TCG 分别启动 x86_64 q35 和 aarch64 virt。两者都使用 Alpine 提供的 Linux 6.18.69-0-virt 预编内核。可组合画布支持独立于网络的启动参数，保留原先 Mac 的启动行为。详见[记录 33](learning/33-windows-cross.md)。

- 两套系统均进入 v0.0.6，串口确认 Core 与 Shell 使用独立 PID、UID 1000 客户端和可写存储，拒绝 admin。Canvas 0.2 在 1280 × 800 实际帧上通过指针打开、Esc 收起、离线时钟测试。冷启动 0.1 工作台读回同一测试对象并展开明细。临时联网机获得 DHCP 地址，云端关闭且未加载密钥。
- 老版本 musl 头文件缺少 SO_PEERPIDFD 时，首轮 x86-64 画布出现 core=0。补齐 x86-64 与 ARM64 共用的套接字常量后复测为 core=1。串口突发写入会丢字，测试按字节发送。限制模式下 DHCP 不返回网关，联网测试改用正常 NAT 配置，未访问外部服务。
- 两种架构均通过 GDB 的硬件断点，在 src/main.cpp 的 main 入口读到参数和源代码。Windows 已启动原生 x86-64 图形窗口。未在本机复跑 Mac 全套 make 回归、UTM、Orbit、WPE 或真实推理。两份 ZIP 留在本机，未上传。

## 2026-12-21 · 一台日常 AIOS

UTM 只保留一台 **AIOS**。原 Media A 的包、UUID 和对象盘继续使用。已移除 15 个历史快捷方式并核实所有旧包和对象盘仍在。日常更新固定 `make utm`。Finder 双击 [ai.command](../ai.command) 实测从来宾关机到云端开启，重复执行保留会话。未发送模型请求。见[学习记录 32](learning/32-daily-aios.md)。

## 2026-12-21 · 固定 AI 开启入口（早期多机选择版）

根目录 [ai.command](../ai.command) 支持 Finder 双击和终端调用。脚本根据运行中的 UTM 实例识别项目来宾，再复用原有的凭据通道。旧 Make 目标保留。宿主 `make test-ai` 与 Orbit 包测试通过。独立 Media A 使用一次性随机值实测握手、开启、状态回读和关闭后正常关机，没有发起模型请求。见[串口记录](learning/17-ai-shell.md)。

## 2026-12-21 · Orbit 单标签链接和媒体

复现了无差别拦截新窗口导致的 `Address blocked`。改为在真实手势下检查目标并复用当前标签，细分错误码。WPE 接通 GStreamer，独立 Media 包增加只输出的 HDA。ARM64 QEMU 验证自动弹窗拦截、两种用户跳转与后退、H.264 动画与暂停、AAC 音轨的 440 Hz 输出。独立 UTM 用真实 DeepSeek 组合外置控件，关闭云端后从 B 站首页点击视频，以及手输公开 BV 链接并点前往，均进入视频页，出现连续画面。未获得当时输入的具体链接，未登录或验证整片。详见[记录 31](learning/31-orbit-media.md)。

## 2026-12-21 · 窗口外地址框与独立导航控件

在独立的 **AIOS Orbit Canvas A** 编译部署 0.3 试验节点。真实 DeepSeek 先组合、再重排，外置地址框、前往、后退、前进、刷新全部在 UTM 手动操作。重排前后 actions=5、document=5、shown_document=5，网页内容区像素差异为 0。随后关闭云端并清除密钥，页面内部链接和外置后退仍然工作。宿主、QEMU 回归通过。见[学习记录 30](learning/30-external-controls.md)。普通 A/WA 和 B/C 保持原样，实验仍有单标签、控件种类和专用入口限制。

## 2026-12-21 · A 模式重构设计与画布工作区

- A 的架构边界已确认。[0.3 重构方案](canvas-a-refactor.md)明确让 AI 在通用场景中组合图元、控件和 App Surface，事件经 Binding Engine 与 Core 接入真实业务。A1 至 A5 尚未开发。现有 Orbit A/WA 仍限四方向导航栏，B/WB 与 C/W 保留。
- 原生 Cloud、Canvas 0.2 和 Orbit 已合并顶部操作，收起的输入球半透明悬浮。工作区由 160 × 74 增至 160 × 94 VU。模型提示、发现、上下文、规划、吸附、试排缩略图、命中、结果核验和窗口边界同步更新。保留旧工作台。
- ARM64 基线与 Orbit 已构建。首次组合测试将新版合法位置判作越界，改为贴底与越界 1 VU 成对验证。最终通过 `make test`、`test-render`、`test-protocol`、`test-cloud`、`test-canvas02`、`test-assist`、`test-orbit`、`test-orbit-extra`、`test-orbit-web` 和 `test-orbit-intent`。云端回归使用模拟 HTTPS。
- [学习记录与截图](learning/29-canvas-overlay.md)来自独立的 **AIOS Orbit Canvas Preview**。UTM 实测 W 手动浏览、顶栏恢复、帮助、最大化、输入和取消。真实访问 kernel.org，未调用 DeepSeek，未更新旧 UTM 包或其对象盘。

## 2026-12-21 · Orbit 公网 A/B 绑定

- 已新增独立 UTM 来宾 AIOS Orbit Web A（WA）和 AIOS Orbit Web B（WB）。W 仍是 C 的整窗公网配置。旧 A/B/C 保留回环测试。原有 UTM 实例和对象盘未替换。
- 用两次构建验证真实 DeepSeek。最终镜像中，WA 先生成底部导航并访问 www.kernel.org，再移到左侧，随后只打开中文内核文档。WB 由官网名称定位 www.debian.org，先选紧凑型再改为常规。两次重排前后动作和文档号都为 1。
- 两台都拒绝 HTTP 回环地址，关闭推理后确认密钥清除。WA 的后退及前进、WB 的地址输入和前往按钮均能直接控制公网网页。原系统、策略、打包、三组 Orbit 回归通过。
- [操作说明](../DEVELOPMENT.md#用自然语言打开公网网页) · [调用链、Linux 源码位置、状态与 UTM 截图](learning/28-orbit-public-bindings.md)。模型选择的官网需用户自行核对。暂不提供任意网页控制权和多标签。

## 2026-12-21 · Orbit Web 公网浏览

- 新增独立的 **AIOS Orbit Web**（W），保留原有虚拟机和对象盘。W 沿用 C 的自主界面、临时单标签与原生输入，只有一个控制台，没有模型凭据端口。[使用方法](../DEVELOPMENT.md#直接浏览公网)与[实测截图和调试记录](learning/27-orbit-web.md)。
- 已编译 ARM64 镜像。在 UTM 的 WPE 中打开 Linux 内核官网及 Releases、Debian 中文站和内核中文文档，验证裸域名、返回、地址栏搜索、结果跳转、网页输入、窗口收起恢复、调整尺寸、关窗及重新开启。没有请求 DeepSeek。
- 排查并修复代理与浏览服务共用挂载树导致的 DNS 失效。QEMU 实测两个公网文档提交和像素，回环拒绝无导航，关窗后 UID 1001 至 1003 进程与描述符归零，重开无重放。临时测试开启内核信息日志后通过只读重挂及关机检查。
- 宿主策略和控件、原有 Orbit 两组回归、串口启动、渲染、协议、模拟云端、Canvas 0.2 和上下文辅助测试均通过。当前适合读取公开资料。仅域名 HTTPS 443、IPv4、英文键盘，无持久登录、媒体、下载或多标签。完整公网安全审计和跨文档快速切换时的逐帧验证待做。

## 2026-12-21 · Orbit O1 至 O4 独立实验

- 用户已批准四步，WPE 仅用于自带 App 浏览服务。构建与复现见 [开发手册](../DEVELOPMENT.md#在-utm-使用-orbit)，[学习记录 26](learning/26-orbit.md)列出命令、证据、指标与限制。
- O1/O2 在 ARM64 来宾运行真实 WPE。UTM C 完成网页输入、脚本更新、链接、后退、关窗与 F1 新会话。三轮独立 QEMU 的首次会话和一次重开均验证退出后 UID 1001 至 1003 的进程、RSS、FD 为零。测试修复 initramfs 切根失败、测试站退出与后代回收。另在一次性来宾终止沙箱内容进程，旧页面被清除，Canvas 继续工作，关闭重开没有重放导航。
- O3/O4 在 UTM B 和 A 的独立会话分别接入真实 DeepSeek。B 选择紧凑导航栏，A 现场组合底部导航栏。关闭推理后手动导航，两个模式都观测到第 3 份文档和 2 次原生动作。再让模型把 A 改到左侧，文档、动作数和脚本计数保持。相邻的帧时长对照由原生 Canvas 提交并写帧。
- 已运行原系统回归、宿主控件测试和两套 Orbit 图形测试。保留原有 UTM 实例。A/B/C 仍只浏览本地站点，不支持持久登录或任意第三方安装。完整 0.3、Bubble 可靠投递和长期稳定性仍需独立验证。

## 2026-12-21 · Orbit 与 WPE WebKit 架构评审

- 已确认[选型 0023](decisions.md)。[Orbit](orbit.md) 是首个系统自带 App。设计用同一引擎和受控页面验证 C 完整自主界面、B 预绑定导航栏、A 自由绑定控件。Bubble 继续验证可靠收发。
- [App Surface](app-surface.md)增加跨进程缓冲、焦点、尺寸、输入和写帧契约。[Web Runtime](web-runtime.md)规定平台适配、数据所有权、可信来源、导航与权限。核对现有 Buildroot 2026.02.3 配方为 WPE 2.50.5、原系统纯静态、当前 UTM 2 核 768 MiB。2.54.5 与独立动态库来宾为评审候选。
- 此项记录只覆盖设计与现状核对。尚未取得开工确认，未改运行时代码、下载引擎、编译、启动虚拟机或实测网页。实施结果另行记录。

## 2026-12-21 · 控件绑定与完整 App 界面设计评审

- 用户确认 AI 自由绑定与 App Prefab 预绑定并存，补充内部无需向 AI 注册的完整轻应用和普通窗口。方向见[决策 0021 与 0022](decisions.md)。
- [Canvas Protocol 0.3](canvas-protocol-0.3.md)提出能力发现、L6 绑定编译、L4 授权与业务结果核实。[Bubble 收发推演](canvas-protocol-0.3-bubble.md)对照两种接法、收件合并、重复提交与断线恢复。[完整界面设计](app-surface.md)规定容器与应用内部的可见范围。
- 本次仅修改文档，字段、预算、确认策略、运行环境与实施分期尚待评审。未编写运行时代码、编译、启动 UTM、调用模型或发送消息。当前仍以 [v0.0.6 的 0.2 运行契约](canvas-0.2-runtime.md)为准。

## 2026-12-21 · v0.0.6 每轮上下文、动态重排、呈现计划和结果核验

- 用户批准 C1 至 C4。首版实现与[决策 0020](decisions.md)、[操作与实测](learning/25-context-planning.md)、[运行契约](canvas-0.2-runtime.md)同步。K 管理摘要共享，G 处理重排。默认保留原有过滤工具，扩展摘要必须获准。模型接入仍通过兼容 OpenAI 的后端，没有引入 MCP 运行时。
- Lima 构建通过，Linux 6.18.7 ARM64，697 项 initramfs。最终根文件系统 SHA-256 为 `39321cb70a80c665acf9e80047505532c289ad437cd5106f55019b46543be318`，内核为 `0a646539cb5ac66508e4563cbe0c5587c0bce16fbdf84a387029f9758e02199e`。每次更新前正常关机，启动前分别核对同一次打包前后的配置与对象盘不变。最后核对 UTM 内核与根文件系统均匹配导出产物。见 `build/logs/plan-reuse-build.log` 与 `plan-utm-reuse-before.sha256`。
- UTM 真实 DeepSeek 实验只发自然问题。候选版核对时钟、外拍清单、相机耗时及跨任务让位，发现预览确认后任务仍等待，补充独立写帧结算。针对东京方位题的文字压盖、缺字、对比不足和图形过度集中补充试绘与回执。随后发现原题再问仍可能耗尽 120 秒，改为本地复用与逐批工具名单检查。
- 最终版东京题 3 次请求，1 次提交，16 个图元，显示与场景修订均为 1。原样再问时核验原目标，0 次请求、0 个工具、0 次提交。`make test-planning` 与 `make test-assist` 通过。当前验收范围和待验证项按[学习记录 25](learning/25-context-planning.md)区分。
- 继续询问相机耗时，首次文字重叠被拒，修正后提交一次，旧图未动。两图相隔 2 VU。关闭推理后 UTM 仍能操作「揭晓最慢段」，显示等显示 16 ms。相机图形内部仍有局部拥挤，数值和结论可读。最终两图没有触发让位确认，任务结算修复仅在宿主复测。
- 最终 `make -k test test-render test-protocol test-cloud test-canvas02` 返回 0。覆盖临时盘启动、模拟 HTTPS 的 9 次上下文检查与 23 次恢复请求、多倍率渲染、输入、持久化及冷重启。详见 `build/logs/plan-reuse-host.log` 与 `build/logs/plan-reuse-regression.log`。UTM 留在两图画面，云端已关，来宾凭据和会话历史已清。

## 2026-12-21 · 上下文与动态重排设计阶段记录

- 此前 UTM 中，模型说东京地图已显示，实际仍是时钟、清单和耗时图。本题两次申请、零提交，末次为 `suppressed`，场景修订和显示修订均为 3。没有留存具体抑制分支或地图尺寸，不能断定唯一原因。
- [四项联合评审稿](canvas-planning.md)提出每次推理前获取[最小授权上下文](context-engine.md)、按任务规划呈现、局部重排及[逐目标核验](result-verification.md)。[东京案例推演](canvas-planning.md#东京案例推演)分别核算面积和实际落位。两个候选尺寸仅用于几何分析，尚未经过字形测量、试绘或来宾验证。
- 本轮仅更新文档，未编写实现、变更提示词、编译镜像、运行 UTM 或调用模型。[验收顺序](roadmap.md#上下文与动态重排验收)待批准，v0.0.6 运行能力不变。

## 2026-12-21 · v0.0.6 推理流异常恢复

- [决策 0019](decisions.md)与[学习记录 24](learning/24-stream-recovery.md)记录细分错误码、单工具 32 KiB 与每批 64 KiB 的参数预算、已提交操作的本地回执，以及最多一次的受限续问。按工具名整批检查，防止更换调用 ID 后重放。只覆盖当题恢复。
- `make build` 在独立 Lima 中通过，Linux 6.18.7 ARM64，697 项 initramfs。最终根文件系统 SHA-256 为 `845ad2b36a82dff262020165b96cc270a8717938691301d32b5afa55a53e788b`。来宾正常关机后更新两次，每次都核对该次打包前后的配置、对象盘哈希一致，内核和根文件系统与编译产物一致。日志在 `build/logs/build-recovery.log`、`utm-recovery-before.sha256`。
- 宿主流解码、参数边界、三倍率测量、10 项串口客户端测试通过。沙箱限制 Unix 套接字，使用独立临时目录在沙箱外复测，打包 2 项、Shell 9 项、IPC 6 项通过。日志见 `build/logs/host-recovery.log` 和 `host-recovery-ipc.log`。
- 最终镜像 `make test-recovery` 的 10 个场景、23 次本地 HTTPS 请求通过。另跑 `tools/test-tool-chain.py` 和 `tools/test-boot.py`，长链、取消、重复拦截、重启、持久化通过，见 `build/logs/qemu-recovery.log`。本轮保留自然生成要求，未运行含脚本绘制或整卡样例的 `make test`、`test-render`、`test-protocol`、`test-cloud`、`test-canvas02` 全套回归。
- UTM 真实 DeepSeek 共 4 问。中间版一次自发 `tool_markup`，没有发生提交。最终版外拍清单首个请求参数被拒，修正后仅一次成功提交，实际省略收尾标记，直接转本地回执。下一问相机耗时正常提交，清单保持。已关闭推理并清除会话密钥。离线按键后，两个视图均保留，场景与显示修订为 2，输入代次为 3。

## 2026-12-20 · v0.0.6 主动呈现、内容布局与试绘

[四项选择](living-canvas-layout-proposal.md)已批准。新增 L5 主动选择、VU 内容测量、可读性和控件布局规则、L6 同渲染器试绘及写帧诊断。协议边界见[运行契约](canvas-0.2-runtime.md)与[决策 0018](decisions.md)。模型不能通过参数选择历史兼容模式。

- Lima 的 `make build` 通过，ARM64 内核与 697 项 initramfs 校验通过。修正版根文件系统 SHA-256 为 `0acbea2700629696e9719aae5baebe84f3ee85ef84e8e5a40a1db84afbd764c9`。停机执行 `make utm02`，启动前确认配置与独立对象盘散列未变，包内根文件系统与构建输出逐字节相同。
- `make test-assist`、串口文本的 7 项检查、重新编译的宿主推理测试、独立 QEMU 的 `test-boot.py` 和只读 `test-tool-chain.py` 通过。见 `build/logs/` 中的 `test-assist.log`、`build-adaptive.log`、`boot-adaptive.log` 与 `tool-chain-adaptive.log`。本次禁止以脚本构造绘制请求或调用预写卡片，未运行含此类输入的整套 `make test`、`test-render`、`test-protocol`、`test-cloud`、`test-canvas02`。旧模拟用例只检查了脚本语法，兼容分支未实跑。
- UTM 用真实 DeepSeek 的原问题、失败回执、修正版结果和同尺度对照见[学习记录 23](learning/23-adaptive-canvas.md)。 本轮共 14 次提问，涵盖 4 类交互和 1 道事实题。最终构建实测 20 × 22 VU 的清单与 44 × 35 VU 的耗时图同屏，间隔 4 VU。断开云端后，选择和揭晓互不干扰。灯塔在中间版曾成功，最终同屏尝试却因参数拒绝超时。罗盘转动和复位在中间版验证。保留当前 UTM 画面，核对 `cloud=off key=missing`。

## 2026-12-20 · v0.0.6 解除会话累计次数限制

用户单独批准放开工具调用并更新 UTM。[布局与绘制自检](living-canvas-layout-proposal.md)当时仍是待评审设计，没有修改绘制与布局行为。该次代码变更限于会话执行、错误提示和回归测试。见[决策 0017](decisions.md)与[学习记录 22](learning/22-tool-chain.md)。

- 新增独立只读工具对照实验。旧版在前 9 次调用后中断，新版在同一个问题中完成 8 次模拟 HTTPS 请求、14 次工具调用。重复检测和后续恢复通过。全程未调用收费 API。
- Lima 执行 `make build` 通过，ARM64 根文件系统含 697 项，SHA-256 为 `52a989ca80b40d113f8286e571caa04f29cfc254c47fe39d4bf296a8768fb152`。日志为 `build/logs/build-tool-chain.log`。单跑 `python3 -B tools/test-tool-chain.py`、`python3 -B tools/test-boot.py` 后执行 `make test test-render test-protocol test-cloud test-canvas02`，退出码 0，见 `build/logs/regression-tool-chain.log`。历史绘制夹具只用于独立离线回归。
- 部署前核实 UTM 的 **AIOS Canvas 0.2** 已停止。执行 `make utm02`，重启前校验配置、对象盘散列未变，根文件系统与构建产物逐字节一致。启动后第一串口读到 `net=ready cloud=off key=missing tool_policy=deadline turn_ms=120000`，场景为空，修订 0、1、1。UTM 确认新版本生效，长工具链验证由临时 QEMU 承担。

## 2026-12-20 · v0.0.6 真实 DeepSeek 在 UTM 中组合界面

在 **AIOS Canvas 0.2** 中启用 `https://api.deepseek.com` 和 `deepseek-flash`。第一串口只转发中文问题，来宾通过 HTTPS 调用模型。组合模式不提供整卡预设且拒绝回退到旧接口。本轮未传入绘制文件、运行图形生成脚本或重放模型输出。7 次自然语言提问涉及 4 个任务，会产生 API 用量。原始问题、串口结果、三张 UTM 截图和输入验证见[学习记录 21](learning/21-deepseek-live.md)。

| 任务 | UTM 实测 |
| --- | --- |
| 拍照清单 | 更新前实测。模型前三次提交被拒，第四次通过。电池和镜头可以独立选中，存储卡保持关闭。窗口过宽且“已带”文字固定 |
| 海边灯塔 | 更新前两次传输超限，重编译后重问简化问题，第一次提交通过。8 个标记，开关控制双向光束和灯芯 |
| 方位角罗盘 | 初问只留下标题，整轮未完成。清除临时视图后简化问题，首次提交出现 9 个标记、滑块与按钮。90° 指东，复位回北，点到 178° 接近正南。一次拖动未生效 |
| 相机预览教学图 | 首次提交通过。11 个标记，三段示例按 10∶8∶16 展示。关闭云端后开关仍能隐藏和恢复总耗时 34 ms、括号及等待显示 16 ms 提示。结束时保持来宾运行，确认 `cloud=off key=missing turns=0` |

更新串口纯文本入口、组合提示、拒绝原因和截断摘要。只给正常推理流增加累计传输预算，见[决策 0016](decisions.md#0016　分别限制推理流量与绘制参数)。Lima 内执行 `make build`，复用 Linux 6.18.7-aios，Buildroot 2026.02.3 重建 ARM64 根文件系统。日志 `build/logs/build-live-deepseek.log`。停机执行 `make utm02`，重启前核对配置和对象盘未变。来宾包与 `out/images/rootfs.cpio.gz` 逐字节一致，36,288,214 字节，SHA-256 为 `cb111fa50e8e7cde0f8a7975a3d2cf03deb8b491932bc11649a40d05185fba9d`。

`python3 -B tools/test-utm-text.py` 7 项通过。独立编译执行 `out/host/test-inference` 通过，含分片超限和错误响应边界。临时盘 `python3 tools/test-boot.py` 通过，见 `build/logs/live-boot.log`。本次排除脚本生成的绘图与预设，未重跑下节完整回归。首轮结果仅对应首轮镜像。

## 2026-12-20 · v0.0.6 Canvas Protocol 0.2 首轮验收

用户批准 D1 至 D4。已实现分组图元、通用控件、局部状态与事件、声明式预制件目录和受限用户模板存取。协议实际字段见[运行契约](canvas-0.2-runtime.md)，数据流和调试入口见[学习记录 19](learning/19-canvas-composition.md)与[学习记录 20](learning/20-prefab.md)。

### 构建与自动回归

在 Apple Silicon 的 Lima Linux 构建机执行 `make build`，Buildroot 2026.02.3 重新编译 ARM64 用户态并生成 697 项 initramfs。保留 Linux 6.18.7-aios。构建日志为 `build/logs/build02-final.log`，归档 `rootfs.cpio.gz` 为 36,286,339 字节，SHA-256 为 `96a57c5098bce4b0ad87b5c956048bc6fae86679c88978aca60eb29df3eb76d6`。旧版本号正则导致首次串口回归失败，核对实际响应 `AIOS v0.0.6` 后修正。最终连续执行以下命令，退出码 0，见 `build/logs/regression02-final.log`。

```sh
make test test-render test-protocol test-cloud test-canvas02
```

| 路径 | 实测现象 |
| --- | --- |
| 宿主与串口 | 图元校验、实例隔离、插槽与依赖、原子回滚、权限、对象重启恢复通过。8 和 16 px/VU 验证显隐像素、裁剪、控件、失效命中，另测 8.5 px/VU 吸附 |
| 旧工作台与 Cloud | 协议工作台启动、输入和重启，模拟服务的受控工具、超时、中断、清密钥通过 |
| QEMU + 模拟 HTTPS | 请求 `Show Tokyo time on an analog clock. Let me hide the second hand.`。固定响应发出发现、检查、提交和复查。提交内声明临时 `local/Dial` 并实例化，来宾无此内建定义。关闭推理后从实际帧提取秒针角度 119.99°、126.01°、131.99°、138.01°。隐藏时分针从 50.38° 变到 50.70°。复位、拖到 (17, 21)、移动后的点击与键盘操作通过。图像文件为 `build/logs/canvas-02-*.png` |
| QEMU + 临时对象盘 | 未预览即确认被拒，明确确认成功，重复保存被拒。另起 QEMU 进程挂同一临时盘，恢复 `user/u1000/Saved@1.0.0`，不传新参数被拒。重新绑定后看到新文字，点击改变开关。见 `build/logs/prefab-restore-serial.log` |

### UTM 窗口实操

1. `make utm02` 生成独立的 `out/AIOS-Canvas02.utm`，在 UTM 启动 **AIOS Canvas 0.2**。保留此前五台虚拟机及其数据盘。首个公开快照为空，场景、视口、目录修订依次为 0、1、1。第二串口 `python3 tools/utm-connect.py --canvas02 --check` 握手通过，未读取凭据。
2. `make dial02` 从第一串口传送 7,358 字节的结构化请求。回执为 `committed`，新增定义仅有 `local/Toggle`。五个节点依次为 `workspace`、`face`、`time`、`seconds`、`reset`。回读确认窗口 (56, 15)、48 × 64 VU，画区 40 × 40 VU，70 个标记。开关与复位后修订为 1、1、2。公开快照保存在 `build/logs/utm-canvas02-inspect.json`。最终脚本独立计算刻度，输出与此次提交的 JSON 文件逐字节相同。
3. UTM 实际窗口 11:42:37 出现三针和数字时刻。11:42:42 点击「显示秒针」，开关变灰，红针消失，11:42:45 文字仍在走。11:42:49 点击「复位」，红针恢复到第 49 秒，11:42:54 继续前进。来宾显示「本地规则」，保留运行。以上 PNG 来自 QEMU 自动回归，UTM 结果按窗口观察单列。

本轮没有运行 `make test-live` 或 `make test-online`。模拟响应与直接提交可以验证协议和本地渲染，真实模型能否自主生成合格图元仍需单独验收。跨来源复用目前用受信模拟定义验证，未安装真实 App。剩余范围见[路线](roadmap.md#canvas-protocol-02-验收)。

## 2026-12-19 · Prefab 架构确认与 Canvas Protocol 0.2 评审准备

**本次只更新文档。** 已按[决策 0014](decisions.md)将 Prefab 纳入 [Object、Capability、Prefab、View](architecture.md) 架构，补充[第三方软件开发框架](application-framework.md)与 System、App、AI、User 四类预制件的生命周期。同步项目约定、愿景、路线和上下文边界。

当时仅完成 [Canvas Protocol 0.2](canvas-protocol-0.2.md) 和[三组交互推演](canvas-protocol-0.2-examples.md)，运行版本为 v0.0.5。后续实施见上文。

## 2026-12-19 · v0.0.5 主动绘制与空白首页

**当时 UTM 入口为 AIOS Cloud。** 当前原子操作、预设与边界见[协议清单](canvas-protocol.md#当前已实现的-ui-原子操作)，排查方法见[学习记录 18](learning/18-proactive-canvas.md)。

- 更新前用临时 QEMU/HVF 来宾复现 `show me the time`。DeepSeek 返回 `system_time ok` 和时间，画面没有时钟。离线也仅返回文字。现在展示时间与读取时间分开处理。模型可用通用选项卡辅助比较或分步讲解。移除 Cloud 左下角四个按钮、对应热点、相机工具、离线样例与演示快捷键。保留旧版实验包和对象盘。
- 在 Apple Silicon 的 Lima Linux 构建机执行 `make build`，重新编译 ARM64 图形进程并生成根镜像。Linux 6.18.7 的 `Image` 保持 9,836,552 字节，SHA-256 为 `0a646539cb5ac66508e4563cbe0c5587c0bce16fbdf84a387029f9758e02199e`。最终 `rootfs.cpio.gz` 为 36,211,865 字节，SHA-256 为 `a234dfeeaace7ef7d2c380a772141f664eb074563b52b91cf57fda5a54bd52e6`。构建日志见 `build/logs/cloud-interactive.log`。
- `make -j4 test test-render test-protocol test-cloud` 通过，日志见 `build/logs/interactive-tests.log`。包括 Unix 套接字与串口回归、两个显示倍率下的空白首页和标签命中、历史工作台、模拟 HTTPS 的只读时间后复核、仅文字拒绝、503 时保留初稿、取消及历史隔离。QMP 点击原左下角坐标未改变视图，`R` 不再填入演示。切换标签时没有新的 HTTPS 请求，切回后正文像素一致。最初的受限宿主环境禁止 Core 打开本地套接字，完整回归已在允许套接字的环境重跑通过。
- 真实 `make test-live` 使用隔离 QEMU 来宾、临时数据盘和运行时凭据。`show me the time` 和 `compare Linux pipes and shared memory for local IPC` 均观察到检查、提交和最终答复。帧缓冲证据位于 `build/logs/canvas-cloud-live-clock.png`、`canvas-cloud-live-comparison.png`、`canvas-cloud-live-comparison-second.png`。点击第二个标签正文发生改变，时钟仍在。没有保存真实串口正文。测试来宾随后关闭云端并正常关机。
- UTM 实测单独完成。确认 **AIOS Cloud** 已停止后执行 `make canvas`，启动前核对配置与对象盘 SHA-256 一致，包内内核和根镜像与导出文件逐字节相同。启动并 `make connect` 后，图形小球输入 `show me the time`，看到东京时钟从 01:40 更新至 01:41。第一串口提交“在 Linux 里管道、共享内存和 Unix 套接字分别适合哪些场景？”后依次出现 `canvas_inspect ok`、`canvas_apply rejected`、`canvas_apply committed`、`AI done. tools=3`。第一次拒绝的具体字段未记录。最终窗口显示三个选项。点击“共享内存”，选中颜色与正文同步变化，时钟保留。最后清空测试视图，重新允许绘图，保留已启用云端的空白画布。

**当前限制**　比较卡一次显示一组 2 至 4 项。默认区域被占用时放弃覆盖，用户可以先移开原视图。展示复核有额外的网络开销。模型决定是否提出绘制，无法保证所有自然语言表述的结果一致。中文输入仍走第一串口。

## 2026-12-19 · v0.0.5 AIOS Cloud 首轮交付记录

阶段 3.1 至 3.3 已在 ARM64 来宾验证。自编译 Linux 6.18.7、Buildroot 2026.02.3、BusyBox 1.37.0、libcurl 8.20.0、OpenSSL 3.6.2、CA 20260223 和 nlohmann/json 3.12.0。完整依赖与 SHA-256 位于 `out/images/packages.json` 和 `out/images/SHA256SUMS`。主机头文件由 `tools/setup-json.sh` 固定版本并校验。

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| `Image` | 9836552 | `0a646539cb5ac66508e4563cbe0c5587c0bce16fbdf84a387029f9758e02199e` |
| `rootfs.cpio.gz` | 36205386 | `6580e2169eaee00e41008349fabde7f4c874bacf6be9bcb267b04dffdf766e70` |

### 实际 UTM 交互

1. UTM 5.0.9 新建 **AIOS Cloud**，使用 2 vCPU、768 MiB、共享网络、独立 32 MiB 对象盘。首轮启动发现 BusyBox hush 不支持 `set -f`，且 UTM 先枚举平板和鼠标，降权后才出现的键盘无法打开。修复 DNS 字符校验并按设备能力等待，详情见[学习记录](learning/17-ai-shell.md)。通过第一串口 `ai off` 和 `poweroff` 正常关机，核对停止状态后更新。更新前后配置和对象盘哈希一致，内核与根镜像逐字节匹配。旧四台虚拟机没有更新。
2. 最终版串口观察到 `Welcome to AIOS v0.0.5`，`event0/1/2` 为 Tablet、Mouse、Keyboard，图形进程 UID 1000、Core 可用，1280 × 800，DHCP 取得 `192.168.64.2`。第二串口无凭据握手和 `make connect` 成功，第一串口 `ai status` 显示 `net=ready`、`cloud=on`、`key=loaded`、`model=deepseek-flash`。
3. 中文串口请求模型使用内置示例分析相机预览变慢。实际收到 `canvas_discover ok`、`canvas_inspect ok`、`canvas_apply committed`、`AI done. tools=3`。回答明确使用示例，采集 10 ms 不变，处理增加 1 ms，等待显示增加 12 ms。画布出现对比图和假设推演控件。没有连接实体相机。
4. 图形入口按 `/` 展开小球，输入东京时钟请求后回车。UTM 窗口看到右侧东京时钟、原图和推演同时存在，底部已回到小球与一行英文摘要。极快的自动按键曾出现漏字，按每键约 130 ms 的速度重试成功。当前没有图形中文输入法，中文问答走串口。验收后保留该 UTM 实例运行，构建机独立停止。

### 分层回归

- `make build` 验证 697 个 initramfs 条目与 ARM64 静态 ELF。构建日志为 `build/logs/cloud-input.log`。
- `make -j5 test test-render test-protocol test-cloud test-online test-canvas` 与 `make test ACCEL=tcg` 通过。日志为 `build/logs/cloud-final-tests.log`、`cloud-tcg.log`。覆盖 IPC、对象恢复、旧版画布、三种倍率的网格、闹钟和协议工作台。无凭据访问真实服务 `GET /models` 返回 HTTPS 401，单独验证 TLS 通路。
- 模拟 HTTPS 使用临时 CA 和随机凭据，校验固件分支、隐藏输入、小球展开和取消、流式工具、多轮自定义卡片、历史回传和清除、单次授权、越权关机拒绝、结构化输出、未授权响应、断流、超时、取消和流式中途关闭。串口证据为 `build/logs/cloud-serial.log`，来宾帧见 `canvas-cloud-{home,entry,draft,collapsed,card}.png`。
- `make test-live` 在修复 UTM 输入枚举前的联网候选镜像上，使用独立 QEMU 临时盘与第二串口运行真实 DeepSeek 东京时钟示例，核对 `canvas_inspect`、`canvas_apply`、最终回复及 `ai off`。真实测试不写串口正文，保留 `build/logs/canvas-cloud-live-clock.png`。最终镜像的真实服务验证为上方 UTM 交互。云端测试可能产生 API 费用。
- 已将宿主提供的文本剪辑权限收紧到 0600，检查 Git 忽略范围。核对 Git 可见文件、日志、导出镜像、解压后的根归档与新 UTM 包，未检出该凭据明文。仅验证本次构建和日志，不能代替对内存、快照或外部服务的安全保证。

后续提案为[统一上下文服务](context-broker.md)。本阶段仅实现短文本历史、场景的受限读取和一次性状态授权。尚未实现通用状态快照、持久偏好、跨会话检索或本地推理。


## 2026-12-19 · v0.0.4 工作台网格吸附

更新原生工作台拖动交互，沿用协议版本 0.1。时钟、相机分析和推演窗口以左上角吸附背景点。横纵间距均为 3 VU，默认布局已对齐。蓝点、辅助线和顶栏坐标预告落点。松手时仅在位置变化时提交一次 `move`，按 `Esc` 取消。[原理与实验](learning/13-protocol-workbench.md)记录了虚拟输入、边界和坐标换算。

- **构建与部署。** 使用 Lima、Buildroot 2026.02.3 重新编译 ARM64 用户空间，沿用原内核。`rootfs.cpio.gz` 为 25,693,785 字节，SHA-256 为 `05410ce8a82a628b220d4e0b6de0cbd475e47a238c0b2c2f0c67384c833733a8`。确认目标机已停止后用 `make canvas` 更新。启动前逐字节核对内核与根镜像，配置和原数据盘的 SHA-256 均与更新前一致。见 `build/logs/grid-compile.log` 和 `grid-utm-preserved.sha256`。
- **UTM。** 实际启动 **AIOS Canvas Protocol**。在 UTM 窗口观察到相机分析窗拖动时顶栏显示 (53, 12)、(2, 12) VU，蓝色锚点与辅助线对齐背景点。实际拖动对象为分析窗，时钟的精确位移与松手结果由隔离测试机验证。
- **宿主及 QEMU/HVF。** `make -j3 test-protocol test-render test` 通过。8、8.5、16 px/VU 覆盖居中偏移、半格舍入、边界、预览与提交、固定保护。USB tablet 把时钟拖动 (−70, +20) 像素，静态标题实际移动 (−72, +24) 像素。预览未提交，松手只记录一次 `CP move clock 107,18`。分析窗取消与固定时均无提交，解除固定后靠左上边界记录 `CP move analysis 2,12`。图表、滑块、闹钟、重启及串口回归通过。证据在 `build/logs/grid-tests.log`、`protocol-serial.log` 与 `canvas-protocol-snap-preview.png`。
- **网络现状。** 本次未更改联网配置。UTM 包无虚拟网卡，内核未启用 `CONFIG_INET`、`CONFIG_NETDEVICES`，根镜像未包含 libcurl 或 CA 证书。阶段 3 计划优先用 DeepSeek 验证可配置的兼容后端。

## 2026-12-19 · v0.0.4 Canvas Protocol 0.1

[四项决策](canvas-protocol.md#已确认的取舍)已确认。首轮实现本地 C++ 运行时、原生窗口、整数 VU 布局和有限的文字问答。通过时钟观察真实状态读写，通过示例延迟图验证按需解释与无副作用的推演。详细入口见 [README](../README.md)、[运行时](learning/11-canvas-protocol.md)、[闹钟](learning/12-clock-core.md)、[问答与图表](learning/13-protocol-workbench.md)。

### 构建和交付

在 Apple Silicon 上使用 Lima Debian 12 与 Buildroot 2026.02.3。沿用项目自编译的 ARM64 Linux 6.18.7-aios 内核。本轮重新编译静态 C++ 用户空间并生成 initramfs。第一次抓帧发现“旧版”的“旧”缺字，补齐字形收集来源后重新构建，最终画面两行标签均可读。编译日志为 `build/logs/protocol-compile.log`。`make canvas` 生成独立的 `out/AIOS-Protocol.utm`。用 `cmp` 逐字节核对包内两份启动文件与测试镜像一致。旧版包和各自的持久盘独立保留。

| 启动文件 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Image | 8,550,408 | `f08b9bf15c1845d16f1104daec02174d694521c0bb61d4362c65828932154e85` |
| rootfs.cpio.gz | 25,690,423 | `d7059c89b989881ace1c602ca141e5696746ee28df3ac84a4b50fff80cd3a2f6` |

### UTM 图形窗口

在 UTM 注册并启动 **AIOS Canvas Protocol**，2 个 vCPU、768 MiB 内存、VirtIO GPU、USB 输入、独立 32 MiB ext4 盘。实际窗口中看到 1280 × 800 画布、东京时钟跨分钟更新、旧版 22 ms、新版 35 ms。等待显示从 6 ms 调至 9 ms 时，假设行和右侧总延迟从 25 ms 同步变到 28 ms，原始两行不变。UTM 保存的画面含移动后的卡片和「分析与推演已固定」提示，已复制到 `build/logs/utm-protocol.png`。

窗口自动操作曾遇到 macOS 捕获失败，随后检测到用户交互。这里只记录观察到的状态变化，未接管复位。逐项输入断言、闹钟写入和重启在下方临时机完成。收尾时 `utmctl status` 报告 `stopped`。专用 Lima 构建机亦已停止。

### 隔离回归

| 入口 | 本轮实测 | 证据，位于 `build/logs/` |
| --- | --- | --- |
| `make test-host`，由 `make test` 调用 | 协议、布局、重试与保护、两个场景、存储、4 组 JSON、9 组 Shell、6 组 IPC 测试通过 | `v004-full.log` |
| `make test-render` 和 `make test-media` | 8 与 16 px/VU 的边界、独立更新及命中移除通过。旧版三张照片和 200 帧视频通过 | `v004-full.log` |
| `make test-protocol` | QEMU/HVF 图形来宾以 UID 1000 运行，发现版本 0.1、10 种节点、7 类操作。串口问答、仅文字、恢复、指代、三阶段选择、滑块、展开、闹钟、时钟移动、清空、恢复、重启、关机通过 | `protocol-qmp.log`、`protocol-serial.log`、`canvas-protocol-*.png` |
| `make test` 与 `make test ACCEL=tcg` | 11 份校验值、250 项 initramfs 内容、打包测试通过。两种加速模式均验证串口、权限、订阅回收、重启、冷启动和缺盘降级 | `v004-full.log`、`v004-tcg.log`、`protocol-serial-hvf.log`、`protocol-serial-tcg.log` |
| `make test-canvas` | 旧参数 `aios.canvas=1` 的图形来宾完成媒体、勾选、重启和关机回归 | `v004-legacy.log`、`canvas-serial.log` |

临时图形机使用 512 MiB 内存，单独设置 RTC 基准为 UTC 2026-12-20 22:00，等价于东京周一 07:00。未修改宿主或 UTM 时钟。串口推演 6 ms 得到 25 ms。QMP 点击绿色段后移开指针，再问“展开这里”返回 `Detail process`，对应画面为 `canvas-protocol-point-and-ask.png`。连续拖动滑块后读到 `wait=11 total=30 source=35`。原始两行的条形、标签和总数区域在拖动前后像素逐字节相同。取消闹钟无提交，确认后读到 `alarm=1 minute=420 rev=1`，提示触发，重启再次读到同一修订。关机前 ext4 重挂只读。

### 仍待验证

问答使用有限规则。宿主 JSON 实验与来宾工作台运行各自的场景。尚未接入模型、语音、MCP、外部程序窗口、通用文本排版或真实相机数据。示例采用串行单帧假设，不能做设备性能结论。工作日提醒依赖运行中的图形进程，无声音或唤醒。未验收整个阶段 3 和阶段 4。

## 2026-12-19 · Canvas Protocol 0.1 设计评审（历史）

按用户更正，体素（VU）专指原生界面的最小逻辑布局单位。v0.0.3 中的颗粒、浮雕和聚散效果留作历史实验。新增产品要求是让 AI 在系统与软件使用过程中，根据文字、语音和指向适时生成辅助图解、可视化与交互，帮助用户理解、验证和决策。用户可以只听讲、随时打断或收起说明。

已同步 [AGENTS.md](../AGENTS.md)、[愿景](vision.md)、[架构](architecture.md)、[路线与验收](roadmap.md)和[决策](decisions.md)。新增 [Canvas Protocol 评审稿](canvas-protocol.md)与[交互推演](canvas-protocol-examples.md)。以上四项取舍在随后的实现阶段获用户确认。

评审时仅更新文档，推演中的消息、数值和反例是设计预期。当时可运行基线为 v0.0.3。

## 2026-12-18 · v0.0.3 Living Canvas 原生图形原型

在阶段 2 的 Core 与存储之上先验证原生画布。沿用 Apple M2 Max、Lima Debian 12、Buildroot 2026.02.3 和 Linux 6.18.7，重新编译显示、USB 输入、RTC 相关内核配置和静态 ARM64 C++ 画布。编译日志见 `build/logs/canvas-compile.log`。编译结束后已单独停止 Lima 构建机。

### UTM 窗口验收

`make canvas` 生成 `out/AIOS-Canvas.utm`。UTM 5.0.9 中实际启动 **AIOS Living Canvas**，2 个 vCPU、768 MiB 内存、VirtIO GPU、USB 输入、独立 32 MiB ext4 数据盘。观察到 1280 × 800 画布、时间更新、鼠标指针、雪山照片、中文拍摄清单和视频控件。UTM 保存的后续画面中照片为马特洪峰，进度显示 00:01，已复制到 `build/logs/utm-canvas-2335.png`。窗口点击验证中断，键鼠自动化验收在下述独立来宾中完成。收尾时 `utmctl status` 返回 `stopped`。旧的两个串口包仍保留。

已用 `cmp` 验证 UTM 包内的启动文件和命令行测试镜像逐字节相同。

| 启动文件 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Image | 8,550,408 | `f08b9bf15c1845d16f1104daec02174d694521c0bb61d4362c65828932154e85` |
| rootfs.cpio.gz | 25,327,496 | `764b7a97c7535de769101347b5e43ce01c77ca512a45bc3f8c6a8f37a33a572a` |

### 隔离测试

- `make test-canvas` 通过。QEMU HVF、2 个 vCPU、512 MiB、临时盘和 USB 键鼠。串口出现 `Canvas ready 1280x800 uid=1000 checks=1 core=1`。QMP 点击第二项后，串口读到 `canvas_checks 1 3`。拖动、切换布局、播放、暂停、调节颗粒、照片聚焦、清空与恢复均执行。对比抓帧，边缘改变，照片内部 400 × 198 区域完全一致。视频两次抓帧不同。重新启动后读取 `checks=3 core=1`，关机前 ext4 重新挂载为只读。
- 图形自动化记录在 `build/logs/canvas-test.log` 与 `build/logs/canvas-serial.log`。同目录 `canvas-home.png`、`canvas-settings.png`、`canvas-coarse.png`、`canvas-focused.png`、`canvas-sunrise.png` 和 `canvas-reboot.png` 是 QEMU 显示输出的不同状态。
- `make test-media` 通过。Mac 上解码三张照片和 200 个不同视频帧，验证颜色、越界索引与循环。此次宿主解码加抽样检查为每帧 2.55 ms。未测量 UTM 实际显示帧率。
- `make test` 与 `make test ACCEL=tcg` 均通过。包括 Store 测试、8 项 Shell、3 项 IPC、11 个产物校验、249 条 initramfs 条目检查、临时 UTM 包更新测试、授权与订阅、重启、冷启动和缺盘降级。记录在 `build/logs/native-hvf.log` 与 `build/logs/native-tcg.log`。

### 调试结论与范围

最初有 fb0 却未出图。在没有图形文本控制台的环境中，重新提交显示模式后，VirtIO GPU 获得活动输出。显示端检查跨度与通道布局。光栅器限制阴影范围，文字、图片和视频单独采样。内核路径与实验见[显示与输入](learning/10-living-canvas.md)，素材与解码代价见[原生媒体](learning/native-media.md)。

当前交付为本地 2.5D 场景，使用两种预设布局、固定字形和内置媒体，支持三项清单的勾选持久化。没有通用三维引擎、用户文件导入、动态字库、模型调用或场景指令解释器。后续先将场景和命中区域从固定组件提取到可校验的视图描述，再验证对象引用和跨分辨率布局。

## 2026-12-18 · v0.0.2 Phase 2 验收

在下方列出的 M2 Max、Lima Debian 12、Buildroot 2026.02.3 和 UTM 5.0.9 上完成。Linux 6.18.7 重新编译，加入 AF_UNIX、PCI、VirtIO 块设备与 ext4，保留离线串口。Buildroot 将独立的静态 ARM64 Core、Shell 和数据盘挂载脚本打包进 initramfs。构建机 e2fsprogs 版本为 1.47.0-2+b2。Debian 编译机已在测试后停止，可独立运行目标机。

### 在 UTM 窗口中实际验证

使用 `make utm` 输出的 `out/AIOS-Phase2.utm`。首次启动前比较了包内内核与 initramfs，和下表两项逐字节一致。原有的 `out/AIOS.utm` 仍对应下方 v0.0.1 的校验值。以下为 UTM 内置串口窗口人工观察记录，自动化 QEMU 日志单独列在后面。

1. 在 UTM 列表选中 **AIOS Phase 2** 并运行，看到 vda 容量 32 MiB、ext4 读写挂载及 v0.0.2 欢迎语。首次启动时最后几行内核日志与提示符有交错，命令正常响应。Shell PID 为 46，Core PID 为 45。执行 `caps` 看到十个注册项。
2. 输入 `watch`、`put note Hello AIOS`、`get note`、`admin`、`status`，观察到下列回复节选。写入通知与写入应答都携带请求号 4，普通用户的管理操作返回拒绝。

```text
EVENT 4 object.changed note 1
OK 4 note 1
OK 5 note 1 Hello AIOS
ERR 6 denied
OK 7 pid=45 uid=1000 subscribers=1 storage=ready
```

3. 空行按 Ctrl+D 后再次看到欢迎语，Shell PID 改为 49，Core PID 仍为 45，订阅数变为 0。输入 `reboot` 后再次进入 Linux，`get note` 返回 `OK 1 note 1 Hello AIOS`。
4. 重新 `watch`，执行 `put note AIOS 白板`，收到 `EVENT 3 object.changed note 2` 与 `OK 3 note 2`。退订、读回并列出键后执行 `poweroff`，确认 UTM 窗口回到可启动状态。再从该窗口点击播放冷启动，输入两条命令得到以下结果。保留此演示对象供复查。

```text
Welcome to AIOS v0.0.2
AIOS > status
Core: running
Kernel: Linux 6.18.7-aios
Architecture: aarch64
Shell PID: 48
OK 1 pid=47 uid=1000 subscribers=0 storage=ready
AIOS > get note
OK 2 note 2 AIOS 白板
AIOS >
```

### 可重复验证

| 入口 | 本次结果 |
| --- | --- |
| `make build`、`make utm` | 从源码编译目标内核和用户空间。11 项哈希通过，归档有 244 个条目。更新包前后空盘哈希不变。临时包升级测试保留配置与修改过的盘，拒绝缺失或长度错误的盘 |
| `make test-host` | C++ 存储测试、8 项 Shell 测试和 3 项协议测试通过。包括双客户端、无效帧、权限、断连清理、超时、损坏记录、容量、不同 UID 的键隔离和强制结束 Core 后重启读回 |
| `make test`、`make test ACCEL=tcg` | HVF、TCG 均通过。每轮用新临时盘验证事件、退订、拒绝、清屏、Shell 重拉起、重启和只读重挂载。完全退出 QEMU 再开新进程，读到第 2 版中文对象。去掉数据盘后仍能查询、关机，读写返回 storage 且无写入事件 |
| [LLDB 断点实验](learning/09-virtio-ext4.md) | TCG 调试来宾使用临时盘。一次 put 命中 unix_stream_connect、ext4_sync_file、virtblk_add_req、vfs_rename、ext4_sync_file。跟踪到 kjournald2 的批量块请求。读回 `OK 2 trace 1 from-lldb` 后正常关机 |

| 产物 | 字节 | SHA-256 |
| --- | ---: | --- |
| Image | 7,415,816 | `437b62675026ccfa9b0c6298836003b2215dbf33c7370d209a1a4da6f156f821` |
| rootfs.cpio.gz | 581,530 | `8215504a76874aeb025939a3ea75491a081a8f52660d14ce0ddb5eab835f1da7` |
| data-empty.img.gz | 33,208 | `41fe78efece8779443bab32a99684431ded2f3913652a0f57273966204cb3bbf` |

本机 `build/logs/` 下的 `phase2-kernel.log`、`phase2-utm-final.log` 记录构建，`phase2-hvf.log`、`phase2-tcg.log` 记录自动化测试。完整串口为 `phase2-hvf-serial.log` 和 `phase2-tcg-serial.log`，调试记录为 `phase2-debug-lldb.log` 和 `phase2-debug-serial.log`。实际数据盘会变化，不纳入可再生镜像的 SHA256SUMS。

### 已知边界

对象仅保留最新文本和修订号，每 UID 最多 64 个键，每值至多 256 字节。当前只有同 UID 实时通知，同一 UID 下的应用共享访问范围。正常冷启动和进程异常恢复已验证，尚未进行宿主断电、介质故障或长期压力试验。下一步是 [阶段 3](roadmap.md) 的推理接口、云端调用与受控工具调用。

## 2026-12-18 · v0.0.1 First Boot（历史记录）

### 环境与版本

| 组件 | 本次实测 |
| --- | --- |
| 开发主机 | Mac14,5，Apple M2 Max，12 核，32 GiB，arm64，macOS 27.2.1，开始时约 805 GiB 可用，kern.hv_support 为 1 |
| 开发工具 | Xcode，Git 2.54.0，GNU Make 3.81，Python 3.9.6。开始时已有 UTM，PATH 中没有 Homebrew、Docker、Lima 或 QEMU |
| 构建环境 | 项目内的 Lima 1.2.1，Apple VZ，Debian 12 ARM64 genericcloud 20261217-2695，10 个虚拟 CPU，12 GiB 内存，45 GiB 稀疏虚拟磁盘 |
| 目标环境 | UTM 5.0.9 中的 QEMU 10.0.12，ARM64 virt，HVF，双核，512 MiB，PL011，GICv3 |
| 工具链 | Buildroot 2026.02.3，Binutils 2.44，GCC 14.3.0，musl 1.2.6 |
| 目标软件 | Linux 6.18.7，BusyBox 1.37.0，C++17 AIOS Core 与串口 Shell |

### 工程和构建

- 阶段 0 已完成。工程从空目录初始化 Git main 分支，定义分层、验收、接口和开发约定。环境版本、下载地址和校验值见 [版本文件](../tools/versions.sh) 与 [配置](../configs/aios_defconfig)。
- `make setup` 已复测。项目内的 QEMU 入口可用 HVF 创建暂停的虚拟机并通过 QMP 退出。已导出并反编译设备树，核对 UART 地址、时钟、内存和中断控制器。
- `make test-host` 的四组测试通过。用 Clang 的 AddressSanitizer 与 UndefinedBehaviorSanitizer 重编译测试也通过。包括 128 字节边界、超长行、嵌入 NUL、非法命令、EOF 和电源操作拒绝。
- 首轮动态链接构建生成约 5.9 MiB 内核与 1.8 MiB 压缩 RootFS。发现 macOS tar 可能加入 AppleDouble 文件，让目录比较误判为配置变化。修正后同时设置 COPYFILE_DISABLE 和过滤规则，且在最终归档清单中检查。第二轮选用静态 musl 和 Buildroot 内置的 busybox-minimal.config，进一步精简系统。

### 阶段 1 验收通过

| 入口 | 观察到的结果 |
| --- | --- |
| `make build` | 从源码编译并导出 Image、外置 initramfs、带符号的 vmlinux 和版本清单。Core 为 AArch64 ELF64 静态程序 |
| `make run` | 关闭 Debian 构建机后再次用 HVF 启动。PL011 注册为 ttyAMA0，Linux IRQ 为 13，执行 /init 后进入 AIOS。输入 status 后得到下方输出，poweroff 使 QEMU 正常退出 |
| `make debug` | TCG 起始 PC 为 0x40000000。LLDB 硬件断点命中 0xffff8000803c08c0，对应 start_kernel，init/main.c 第 911 行。上层为 __primary_switched，head.S 第 246 行。断开后继续启动并正常关机 |
| `make test` 与 `make test ACCEL=tcg` | 全部通过。核对 ARM64 Image、242 个归档条目、控制台节点、BusyBox 链接、Core 与 inittab。验证 help、version、status、uptime、clear、非法命令、超长行、空行 Ctrl+D 后重新拉起、整机 reboot、poweroff 与退出码 |
| `make clean` 后 `make build` | 主机 out/images 和 out/host 已清理，保留 Linux 缓存并重建 Core 和 RootFS、重新导出内核。与完整构建比对，10 项校验值全部一致。此结果限于同一构建机和缓存 |

实际串口节选来自 `build/logs/make-run.log`。

```text
[    0.024437] Run /init as init process
Welcome to AIOS v0.0.1
AIOS > status
Core: running
Kernel: Linux 6.18.7-aios
Architecture: aarch64
AIOS > poweroff
Powering off...
```

上面的时间是内核日志时间戳，不含启动 QEMU、初始化虚拟硬件和 Shell 就绪的耗时。内核版本横幅中的编译时间由 Buildroot 的可重复构建选项确定，并非本次操作的墙上时钟时间。

| 文件 | 字节 | SHA-256 |
| --- | ---: | --- |
| Image | 5,140,488 | `25d676de962bab0f27be262ea7bb5f151dbd74ede6f53c46c95b47f74c81d11c` |
| rootfs.cpio.gz | 455,594 | `f0605df119ae5b3c7b253e626303de672f2b5d5ba88c1dd61714ba691bc3c865` |

本次日志在 `build/logs/`。完整编译见 release-build.log。那次导出结束时，正在运行的 Bash 脚本因中途增加构建机依赖而在文件末尾报错。随后检查了脚本语法，在保持脚本不变的条件下，两次独立执行 `make build` 均正常退出，见 incremental.log 和 rebuild.log。验收依据为最终成功的重建和测试。启动、测试与调试记录分别为 make-run.log、serial.log、serial-tcg.log、test.log、test-tcg.log、debug.log 和 source-map.log。

### 边界

当前阶段不包含持久化分区、IPC、对象服务、模型、画布、图形输出或硬件适配。宿主签名只用于新编译的 QEMU 入口，未改写 UTM 应用、主机启动配置或物理磁盘分区。镜像、缓存、虚拟机和原始日志不进 Git。后续工作按 [路线](roadmap.md) 的阶段 2 验收条件推进。

### UTM 图形入口

2026-12-18 用 `make utm` 生成 `out/AIOS.utm`，包内内核和压缩 initramfs 的 SHA-256 均与上表一致。在 UTM 5.0.9 中打开该包，点击「运行」，确认内置串口显示 `Welcome to AIOS v0.0.1` 和 `AIOS >`。界面为串口终端。配置使用 QEMU ARM64 virt、两个虚拟 CPU 和 512 MiB 内存，不启用 UEFI、网络或共享目录。
