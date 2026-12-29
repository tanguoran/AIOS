# AIOS 项目协作约定

AIOS 是一个长期研发和学习项目。目标是基于 Linux Kernel 构建轻量级 AI 原生操作系统，同时通过可复现的实验学习内核、系统架构和 AI 工程。项目发起人有嵌入式相机、Middleware、HAL、ISP Pipeline 和部分驱动经验。解释系统行为时，优先给出实际调用链、数据所有权和调试入口。

## 系统应用与能力登记

每次新增、修改或撤下 App、Core 能力、模型工具、业务动作、设置项、卡片绑定或端口，都要在同一变更中更新[系统应用与 Core 能力全集](docs/capabilities.md)。写清参数、所有者、授权、可用模式与验证方法。新增注册形式时同步扩展 [索引脚本](tools/check-capabilities.py)。先更新正文，再用 `python3 -B tools/check-capabilities.py --write` 刷新索引。Windows 用项目的 `.\.cache\win\python\python.exe` 替代 `python3`。模型工具变更时按[更新流程](docs/capabilities.md#更新流程)同步[参数全集](docs/capabilities.tools.json)及[来宾检查](tools/cross/capability_probe.py)。运行 `.\AIOS.cmd test-capabilities` 或 `make test-capability-guide` 并核对受影响的来宾测试。

## 用户固定入口

**[v0.0.7-preview.1 便携 UEFI 镜像](docs/learning/58-uefi.md)。** Windows 运行 `.\AIOS.cmd portable-build all`、`.\AIOS.cmd portable-test all`、`.\AIOS.cmd portable-export all`。从 `out/portable` 下导出的独立文件夹启动个人副本，保留原始构建盘。公开镜像只从空白模板构建，含白板、WebView、Orbit、文件、终端，不装微信。发布版的 DeepSeek 密钥在来宾顶栏或 F6 手动输入，通过独立口令加密保存，重启后本人解锁。禁止发布使用过的磁盘、固件变量、快照或凭据。验收只用合成密钥和临时覆盖盘。Windows QEMU 的 ARM64 验收与 Mac UTM 实机验收分开记录。下文独立对象盘和宿主串口注入约定适用于开发入口。

**[Orbit 下载](docs/learning/54-orbit-downloads.md)。** 用户主动下载默认进「我的文件 / 下载」。Shift+单击临时另存，Ctrl+J 切换每次询问。持久偏好由 `system.settings` 管理，重名在 `system.files` 新建提交事务内保留两份。浏览进程只接触隔离暂存区，网页、离线卡片和模型不获得文件权限。用 `.\AIOS.cmd test-downloads all` 和 `--linux` 在断网临时盘验收。单独加 `--web` 时仅通过无密钥 WA 下载项目固定版 SQLite 源码包并断网核对内容，禁止使用日常盘。

**个人文件服务。** [第 0 阶段](docs/file-service.md)使用独立的、按架构和配置配对的文件卷。Windows 开发镜像用 `.\AIOS.cmd test-files all` 在新临时盘验证，另加 `--orbit` 或 `--linux` 核对多盘顺序。日常启动不建卷，显式初始化使用 `files-init`。不可拿对象盘、微信资料盘或日常文件卷做故障注入。文件内容与目录由 `aios-files` 持有，`system.files` 当前只给受信图形进程。新增动作同步[已注册能力](docs/capabilities.md#本机文件服务)。[第 1 阶段文件夹卡片](docs/learning/53-folder-cards.md)从 F5 或程序坞进入，使用 `system.desktop` 的 `folders` 分区。运行 `.\AIOS.cmd test-folders all` 及 `--orbit`、`--linux` 临时来宾，核对真实输入、筛选、跨卡刷新、关机重建、位置失效及隐私。`.\AIOS.cmd run-folders` 使用独立临时双盘和合成资料，`--check` 检查该体验，示例不进入日常启动。通用白板摘要只列外框信息。项目授权和应用共享见[后续计划](docs/filesystem.md)。

**系统输入。** [学习记录 52](docs/learning/52-input.md)说明本机输入法、快捷键和剪贴板。开机英文，Ctrl+Space 或顶栏依次切换中、日、英。系统保有组合串和当前窗口的选择权，选词不触发提交或导航，剪贴板不与宿主、模型或普通日志共享。新增编辑器或输入通道后，用 `.\AIOS.cmd test-input all` 验证基础与 Orbit 镜像，Linux 应用镜像追加 `--linux` 验证临时 GTK 与微信未登录设置页。禁止用日常盘测试。

**Windows 原生 Linux 应用实验。** [学习记录 50](docs/learning/50-linux-apps.md)和[程序坞](docs/dock.md)说明统一窗口管理。用 `.\AIOS.cmd linux-build all` 构建，[联网版](docs/learning/51-linux-online.md)双击 `AIOS-Linux-Online.cmd` 或 `AIOS-Linux-Online-ARM64.cmd`，按 F7。微信使用专用网卡和分架构的 64 GiB 稀疏资料盘。Orbit WA 与已有 DeepSeek 配置复用原通道。`AIOS-Linux.cmd` 或 `AIOS-Linux-ARM64.cmd` 仍离线，应用 HOME 临时。各入口分开保存对象盘。`.\AIOS.cmd test-dock all`、`linux-test all`、`test-drag all` 使用离线临时盘。`test-drag all --online` 复测微信联网时的拖动。`linux-test-online all` 单独访问微信登录页和公开 HTTPS，使用临时盘及合成凭据，不登录、不保存登录码、不提交问题。普通构建与发布包不包含 Linux 应用卷或微信。新增兼容入口要同步更新受信目录、[能力清单](docs/capabilities.md)与临时来宾验证。

**v0.0.7 卡片。** [动态卡片与首批绑定](docs/learning/43-ai-web-cards.md)在 Orbit 开发镜像启用 `AIOS_WEB_CARDS`。WPE 浏览服务和离线 UI 服务分别运行，保留无 WPE 基础版。卡片接受[受检的 HTML、CSS 与内联 SVG](docs/html-cards.md)，兼容原有元素声明。只运行镜像自带的 WidgetSDK。模型脚本、私有草稿和凭证不得跨入其他通道。常规 A/B、WA/WB 会预备 daily 预制件，首帧只显示空地址框。`.\AIOS.cmd test-mcp all` 包括临时机动态卡片与编辑回归。[P0 十卡白板](docs/learning/42-surface-cards.md)另加 `AIOS_CARDS` 测试开关。`.\AIOS.cmd run-cards` 试用，`.\AIOS.cmd test-cards all` 验证双架构传输、卡片契约、Core 写入及固定十卡交互。不得将测试页面或阻塞开关加入日常入口。

**[桌面恢复](docs/learning/49-desktop-restore.md)。** 每次正常开机，Orbit 空地址框位于顶栏下方左上角。内容卡片在同一用户和对象盘内恢复。已关闭卡片、设置面板和网页会话不自动打开。原生场景、纯展示 WebView 和有对象绑定的卡片都必须可离线重建。只从 Core 读业务数据，不重放模型请求、输入、导航或业务写入。新增卡片类型时核对保存、重建、关闭和换分辨率，使用 `tools/cross/desktop_test.py` 的临时盘。

**个人对象服务。** [系统对象和授权边界](docs/system-objects.md)适用于基础和 Orbit 开发镜像。新增业务先定义受检的系统数据、操作和本机持久化，再按需要接入视图。Core 持有 SQLite 与计时截止点。新记录显式声明 `data`，HTML 只绑定稳定字段，重排、关闭和重启不产生业务写入。手输正文和清单文字不进云端摘要、视图源码或普通日志。用户明确要求时可用 `system.personal` 创建、追加和修改，删除需本机系统界面单独确认。Orbit 卡片用 `F3` 恢复最近关闭的已保存视图。分别运行 `.\AIOS.cmd test all`、`.\AIOS.cmd test-objects all` 和 `.\AIOS.cmd test-mcp all`，见[独立服务回归](docs/learning/46-personal-core.md)。

**Windows Orbit** 与基础版分开构建。运行 `.\AIOS.cmd orbit-build all` 后，双击 `AIOS-Orbit.cmd` 或 `AIOS-Orbit-ARM64.cmd` 进入无模型的 W 模式，已配置 DeepSeek 的日常入口自动选 WA。用 `.\AIOS.cmd run --base --deepseek` 保留原基础盘的云端入口。各模式各架构单独保存对象盘，WebKit 只读卷不进入普通镜像。用 `.\AIOS.cmd orbit-release all` 进行离线交互、沙箱和媒体验收并打包。真实 HTTPS 单独用 `.\AIOS.cmd orbit-test-web all`，不读用户密钥。见[Windows 浏览器构建和调试](docs/learning/33-windows-cross.md#在-windows-使用-orbit)。

**Windows 开发环境。** 在 Windows 上使用原生 QEMU，双击根目录的 `AIOS.cmd`。无需 WSL。首批虚拟机发行目标为 x86-64、ARM64，保留各自的对象盘。首次双击 `AIOS-DeepSeek.cmd` 由用户在本机配置 DeepSeek Flash，今后 `AIOS.cmd` 自动启用云端。未配置时或显式 `.\AIOS.cmd run` 均离线。验证只用临时盘和假凭据，禁止自动提问。`.\AIOS.cmd release all` 在临时盘验证两种架构后生成本地开发包。见[构建和调试](docs/learning/33-windows-cross.md)。下方 `ai.command` 和 UTM 约定继续适用于 Mac。Windows 的基础镜像验证不能替代 Mac 的 Orbit、WPE 和云端实测。

**固定使用一台 AIOS，固定双击根目录的 [ai.command](ai.command)。** 唯一终端入口是 `./ai.command`，无需先手动启动 UTM、选择来宾或传版本参数。日常机沿用原 Media A 的 `out/AIOS-OrbitMediaA.utm`、UUID、对象盘和双串口。显示名称为 AIOS，`out/AIOS.utm` 是早期串口实验，禁止覆盖或按同名猜选。只检查已运行来宾用 `./ai.command --check`。

- 后续迭代默认在来宾正常关机后用 `make utm` 更新同一包，保留配置与对象盘。日常版本不新建 UTM 实例。其他旧包、实验工具与历史记录保留，隔离测试使用临时 QEMU。不要为了回归重新导入旧包或在 UTM 使用删除虚拟机操作。
- [启动器](tools/ai_start.py) 校验指定包、启动文件、UUID 和串口，等待来宾握手，由本地状态确认是否已开启。禁止失败后切换目标、重复注入或自动提问。修改后检查[回归测试](tools/test-ai-start.py)和[日常启动记录](docs/learning/32-daily-aios.md)。下文按时期描述的历史实验不改变该约定。

## 产品愿景

**The entire computer is a whiteboard.** 整个计算机是一块能与人共同思考、讨论和操作的智能白板。

**帮助用户理解，是 Living Canvas 的首要目标。** 无论是在操作系统设置中，还是在使用软件时，用户都可以用文字或语音说出问题。AI 根据任务、上下文和注意力，主动判断是否需要画图、画什么、何时展开或收起。用户无需先说“画一张图”。简单问题可以只用一句话回答。比较、解释、推演或需要调整参数时，可边讲边画，让用户指着图继续追问、操作和验证。

- **体素是最小逻辑布局单位（VU）。** 组件、间距和窗口外框按 VU 计数，物理像素映射交给本地显示与渲染层。VU 不规定方块外观、颗粒感、浮雕、聚散或三维空间。字形、照片、视频、曲线、精确输入和外部窗口内容保持各自需要的精度。v0.0.3 的方块特效仅是历史实验。详见[画布绘制粒度](docs/architecture.md#画布绘制粒度)。
- **面向 AI 提供可组合的绘制能力。** 原生软件优先提供对象与能力，无需为每种任务预写整套页面。系统提供图元、按钮、开关等预制件、布局、图表、图解、交互演示和窗口。AI 动态组合，允许按用户意愿保存可复用的组合。为传统 Linux 图形程序预留独立表面与窗口管理边界。
- **连续且可打断。** 保留鼠标、触摸、手写等精确操作。支持“展开这里”“回到刚才那张图”等指代。尊重只听、关闭、暂停和恢复。手动、固定和遮挡约束自动排版，用户明确选择后仍允许操作。辅助内容默认不抢焦点、不挡工作区、不反复弹回。区分实测、推断、假设与教学示意。

## 软件模型与第三方开发框架

**Prefab（预制件）已正式纳入 AIOS 架构。** 下列四个概念分别说明数据、操作、可复用的表达定义和当次显示实例。

- **Object** 表示持久数据及其身份，例如消息、联系人、图片和日程。
- **Capability** 表示可发现、可授权、可组合的操作，例如检索、发送和分析。
- **Prefab** 是可版本化的视图定义，声明参数、数据与内容插槽、布局、事件出口及依赖。可以小到一个头像，也可以组合成一个会话面板。定义不携带当前对象的访问权。
- **View** 表示对象在画布上的临时表达。清除 View 不得删除 Object。跨能力传递对象引用，避免依赖特定界面。

### 开发与协作原则

- [第三方软件开发框架](docs/application-framework.md)允许 App 只提供对象、业务原语和状态，也允许 App 自带领域预制件。分别描述可调用动作、可读属性、可订阅变化和可组合的 UI。不要要求每个 App 自建模型、整套页面或绘制引擎。个人 AI 可以混用多个 App 的获准能力、预制件和系统图元。
- 按来源区分 System、App、AI、User Prefab。系统提供通用控件，App 提供领域组件，AI 临时组合，用户可明确选择保存。保存结构、类型化占位和核准的常量，去除私有内容、实时数据、实例 ID、对象句柄、动作凭据与授权。恢复要重查依赖并重新绑定。关闭 View、删除用户定义、卸载 App 和删除业务对象分别处理。
- Personal AI 与 Living Canvas 协作。自然语言和指代交给 L5，Canvas 原生控件的连续输入、动画和绑定更新由 L6 本地处理。经 AIOS 代理的业务读写必须经 L4 审核。跨 App 同屏不授予彼此读取权限，本地可见不自动允许发送给模型。
- 用户已批准 [Canvas Protocol 0.2](docs/canvas-protocol-0.2.md) 的 D1 至 D4。遵循分组图元、声明式 Prefab、受限本地事件和经确认的结构复用。以[运行契约](docs/canvas-0.2-runtime.md)为准。集合订阅、独立第三方安装、业务意图路由仍属后续工作。

## 控件与业务绑定 · Canvas Protocol 0.3

**用户确认的 A 模式定义。** 个人 AI 通过同一套 Canvas Protocol 0.3 决定图元、控件、分组与 App Surface 的几何、层叠、样式、显隐和交互，再把事件绑定到获准的真实业务端口。明确禁止 App 专属布局限制。App 可以声明数据、能力、事件、状态和表面技术要求，不能规定工具栏方位、必选按钮、布局模板、控件顺序、专属绘制指令或专用布局求解器。通用的权限、可信来源、可访问性、实际显示与输入保护仍生效。B 保留开发者预绑定，C 保留自主整窗。

**实现边界。** [原生 Canvas](docs/learning/35-native-canvas.md) 已在常规 A/WA 支持 0.3 局部坐标、端口、可选预绑定、图元和条件控件。共享绘制与输入由 `src/native_*` 提供。禁止恢复 Orbit 专属绘制或四向布局。来宾仍只有一个活动提供方，不得报告为完整通用 A。[A 模式重构设计](docs/canvas-a-refactor.md)中的多应用复用、真实业务、最小权限和重排不重放需分别验收。

**用户已确定同时支持 A 和 B。** [0.3 详细设计](docs/canvas-protocol-0.3.md)与 [Bubble 收发推演](docs/canvas-protocol-0.3-bubble.md)供评审。已批准并实现 Orbit 验证需要的单标签最小子集。通用绑定、安装与 Bubble 业务仍待评审。当前基线仍为 v0.0.6，禁止把提案写成可用接口。

- **A · AI 自由绑定。** AI 发现当前任务允许的动作、属性、订阅和类型，组合系统控件、图元与公开端口，声明事件、参数来源与结果去向。允许没有 App UI 的服务参与。模型不能提供执行地址、脚本、输入凭证或授权。
- **B · App Prefab 预绑定。** App 声明可复用的内部连线及公开参数。AI 可填会话引用、替换开放插槽、混排其他组件。私有动作和目标约束不能被外层改写。预绑定不包含对象实例或授权。A/B 可同屏，单次提交只能有一个业务执行出口。
- L6 Binding Engine 把两种来源编译为同一受检计划，处理局部状态、草稿、选择、命中与只读投影。L4 Core 负责可信身份、能力发现、权限、确认、动作记录和结果核实。系统服务或 App 保有业务事实。逐键输入、普通点击和来信刷新无需逐次请求模型。
- 发现、读取、订阅、绑定、执行、跨 App 传递和模型共享分别核权。试绘、重排、恢复、数据刷新、选词和按键重复不能提交业务。关闭 View 释放绑定，已受理动作另行核实。保存模板时移除私有值、对象、草稿、运行期引用、凭证与授权。
- 区分画布提交、实际显示、业务受理、服务端接受、送达和已读。真实提交关联目标与不可变草稿修订，重复触发合并，结果未知先查原动作，禁止盲重发。收件按授权范围、来源代次、水位与稳定项键合并。展示不自动标已读，撤权清投影，迟到事件不得恢复内容。

## 完整 App 界面与窗口兼容

- 允许开发者交付从轻应用到普通窗口的[完整自主界面](docs/app-surface.md)，内部页面、控件、业务、导航和状态可以完全不注册给 AI。与 A/B 互相独立，可按功能混用。无需把 App 重写为 Prefab。外层容器可以参与画布布局，内部仍由 App 控制。
- 系统负责启动与表面归属、合成、焦点、输入路由和资源隔离。AI 仅能申请获准的容器操作。管理窗口不授予读取内部、截图、模拟输入、业务调用、强制关闭或上传权限。可选的语义接口须单独公开、发现和授权。没有接口时不能替用户在内部发消息或推断业务结果。
- 收起、解除附着、请求关闭、终止进程各有语义。尊重固定、输入捕获、未保存内容和用户拒绝。独立 Windows 实验机以 wlroots 提供 Wayland，已验证官方微信的联网登录页、独立盘冷启动和 GTK 示例。Xwayland 仅测试 xeyes。托盘和真实登录尚未验收。

## Orbit · 首个系统自带 App

- **媒体与单标签导航。** [学习记录 31](docs/learning/31-orbit-media.md)覆盖新窗口、错误提示和播放。只把 WebKit 判为用户手势且匹配本地一次性激活的合法目标转到当前页，不开第二个 WebView。允许单标签后退，禁止自动弹窗、麦克风、摄像头和绕过 HTTPS、站点登录或内容限制。地址栏错误用受控短码，禁止把网页文字或原始 URL 当作诊断。
- `make utm-orbit-media`（W）和 `make utm-orbit-media-a`（WA 外置控件）分别对应历史手动机 **AIOS Orbit Media** 和现已固定为 **AIOS** 的日常机，仅配置输出声卡。只更新已停止的对应包，保留旧机和对象盘。测试 `python3 -B tools/test-orbit-media.py` 和 `make test-orbit-media` 分别跑无声卡及 HDA 来宾。解码自测、来宾像素、虚拟音轨、UTM 公网播放、宿主实际听感分开记录。

- **独立实验 AIOS Orbit Canvas A** 使用 `make utm-canvas-a`、`make connect-canvas-a` 和 `python3 -B tools/utm-orbit.py WA --scene console 'ai orbit status'`，独立包 `out/AIOS-OrbitCanvasA.utm`。只在该机未创建或正常关机后打包。它在公开 WA 会话中启用 0.3 试验节点，几何由模型选择。地址框和各按钮完全在网页外框之外。验证时分开看节点框、按下与释放、actions、document、shown_document 和真实像素。重排不得再导航。使用 `make test-canvas-a`。见[真实 DeepSeek 与 UTM 记录](docs/learning/30-external-controls.md)。现阶段仍是单页 Orbit 适配器，不得报告为完整通用 A。

**用户已确定使用 WPE WebKit，Orbit 是 AIOS 第一个系统自带 App。** 先读[总设计与三种接入验收](docs/orbit.md)、[App Surface](docs/app-surface.md)与[Web Runtime](docs/web-runtime.md)。用户已批准 O1 至 O4。**网页浏览与离线 UI WebView 使用分离的 WPE 服务。** 不要求原生应用使用 HTML，不把网页当作 Canvas 协议，不向普通构建添加 WPE。先读[构建、调试与实测](docs/learning/26-orbit.md)。

- `make orbit-build` 使用项目 Lima 中独立的 `orbit-build`，固定 WPE 2.54.5-1 和 ARM64 依赖。C 由独立客户端调用私有预绑定合成整窗，B 可安排预绑定组件，常规 A 可自由绑定公开端口并混用预制件。三者使用独立 UTM 包 `out/AIOS-Orbit{C,B,A}.utm` 和对象盘。区分静态系统、只读浏览卷、临时会话和云端推理。禁止用已有 Canvas 机试装。
- 用户已要求实际公网浏览。用 `make utm-orbit-web` 构建 **AIOS Orbit Web**（W），独立包 `out/AIOS-OrbitWeb.utm`。W 沿用 C 的自主界面，仅一个控制台，不注入模型密钥。只允许用户主动发起的公开浏览，域名 HTTPS 443，临时单标签。WPE 保留私有网络和沙箱。UID 1003 代理检查 DNS 结果并连接同一公网 IPv4 地址，禁止扩大到内网、明文、任意端口或忽略 TLS 错误。最小化保留会话。关闭直接销毁临时浏览会话。先读[学习记录 27](docs/learning/27-orbit-web.md)。
- **用户已批准 A/B 接入公网浏览和真实 DeepSeek 验证。** 采用独立的 WA、WB 配置。UTM 名称为 AIOS Orbit Web A、AIOS Orbit Web B，包名分别为 `out/AIOS-OrbitWebA.utm`、`out/AIOS-OrbitWebB.utm`。用 `make utm-orbit ORBIT_MODE=WA` 更新已关机的对应包，`make connect-orbit ORBIT_MODE=WA` 只向选中实例的第二串口注入，WB 同理。首轮支持一起布局和导航，后续可仅重排或仅打开新站。只在首次与变更布局时安装控件，A 和 B 通过 `canvas_layout` 申请重排，B 不公开内部端口。见[实测与调试](docs/learning/28-orbit-public-bindings.md)。
- WA/WB 在本机把识别出的地址换成本轮 targetA。明确要求打开具名官网时允许模型提出一个候选主页域名，不能用它替换字面地址。网页、截图、Cookie、手动草稿和历史不向推理端开放。Core 单独核发和消费本轮一次导航授权。安装 UI、重排、恢复或回执重放不能自行导航。检查 actions、document、shown_document 和真实像素。运行 `make test-orbit-intent`、`make test-orbit`、`make test-orbit-extra` 和 `make test-orbit-web`。授权的真实测试结束后 `ai off` 并确认凭据已清除。
- 原配置 A/B/C 继续只允许隔离网络内的受控站点。禁止以关闭沙箱、加载宿主网页、离屏截图或脚本代写模型布局代替验收。`make test-orbit`、`make test-orbit-extra` 均不读取凭据。A/B 实测需取得真实推理授权，只向运行中的对应第二串口注入，结束后 `ai off`。

- App Surface 是通用的应用内容边界，L6 掌握外框、合成和输入。Web Runtime 在独立的来宾用户态进程中管理 WPE、浏览上下文、标签页、页面与导航。Orbit 提供用户可以完整手动操作的浏览器。不要把浏览引擎放进 root Core、模型或 Canvas 主循环。
- 用同一个浏览服务分别验证 A 的系统控件自由绑定、B 的 App Prefab 预绑定和 C 的完整自主界面。C 可向 AI 零公开内部能力，仍能手动浏览。A/B 只暴露经授权的语义。网页内容始终由引擎处理，不能凭可见性读取、上传或自动操作网页。
- 区分容器可见、导航受理、文档提交、内容帧合成和加载结果。试绘、重排、恢复与回执重放不得产生额外导航。地址、历史、账号、Cookie、选区和网页内容默认不进入模型、普通日志或布局模板。网页不能注册系统能力或伪造可信来源与授权提示。
- 保留原有静态 ARM64 基线、所有 UTM 实例与数据盘。浏览实验使用独立配置、构建目录、虚拟机与数据。本地受控页面、真实 HTTPS 与模型接入分开验收。用 `make test-orbit-policy` 离线测策略，`make test-orbit-web` 单独从临时来宾联网。验收须在 UTM 来宾内使用真实 WPE，记录资源和隔离证据。单独全屏启动引擎不能证明画布同屏合成。

## 架构边界

分层从 L0 硬件、L1 Linux Kernel、L2 系统服务与 HAL、L3 AI Runtime、L4 AIOS Core、L5 Intelligence 到 L6 Living Canvas。优先复用成熟的开源基础设施，自研重点是 Core、Canvas 和原生交互。

- Core 管理任务、上下文、对象、能力、权限与资源。模型提出操作请求，Core 负责校验、授权与执行。不得让模型直接执行任意命令。
- L5 决定如何表达，L6 在本地校验场景、布局、渲染、处理交互并更新绑定。模型离线时，本地时钟、拖动、滚动与可用的本地绑定仍能运行。创建控件、收到点击和获得业务授权是三个不同步骤。界面内容和窗口表面本身不授予权限。
- 用户已批准 [Canvas Protocol 0.1](docs/canvas-protocol.md) 的四项取舍。保留 `canvas.discover`、`canvas.inspect`、`canvas.apply` 三个入口，整数 VU 布局配合连续内容坐标，允许不抢焦点的主动辅助，优先实现原生窗口。Wayland、XWayland 与外部 MCP 服务另行评估。已交付能力以[进度](docs/progress.md)为准。
- 图形交付必须在 UTM 中的 AIOS 来宾原生运行。宿主浏览器预览不能作为系统验收。
- 需要推理时统一通过 `IInferenceBackend`。初期只实现兼容 OpenAI API 的 `CloudAPIBackend`，模型、Endpoint 和凭据可配置。支持流式响应、工具调用、结构化输出、取消、超时和错误处理。保留本地、远程和硬件加速扩展，上层不依赖厂商 SDK。
- 只向云端发送当前任务必需且获准的数据。API Key 仅在运行时注入，不进入源码、镜像、Git、日志和示例。

## 画布工作区与系统浮层

- 原生 Cloud、Canvas 0.2 和 Orbit 共享 [workspace.hpp](src/workspace.hpp)。以接近 160 × 100 VU 的完整网格为基准，每个分辨率选取整数像素的 VU，横纵只放完整 3 VU 网格，余数对称留白。根卡片的 x、y、w、h 均为 3 的倍数，卡内元素仍用细粒度坐标。改动后运行 `.\AIOS.cmd test-grid all`。详见[网格与多模态输入](docs/learning/59-grid-and-media.md)。顶部 6 VU 横跨全屏，空白处不绑定操作。品牌、上下文与布局操作、状态、日期或模型、帮助、电源和收起的 Orbit 恢复入口都放在这一行。工作区横向 [0, W)，纵向 [6, H)，拖动可贴边，内部保持 3 VU 网格相位。历史 0.1 工作台独立保留。
- 联网能力、语音或附件有变化时运行 `.\AIOS.cmd test-media all`。用独立临时来宾、测试证书、合成输入和虚拟输出，检查真实声卡采样。按住输入球和选择附件由用户发起，模型不直接取得话筒或文件路径。搜索和朗读开关由 Core 保存。见[语音与附件](docs/capabilities.md#语音与所选附件)。
- 普通对象悬停或选中时显示关闭按钮。应用窗口常显关闭和最小化。Orbit 标题栏 × 和模型发起的合法关闭都[直接结束会话](docs/learning/40-board-motion.md)，不弹确认框。清除浏览历史和未提交输入，原位保留可拖动的空地址框。最小化保留会话。新会话沿用控件布局，未绑定时使用日常版。见[全屏白板与窗口交互](docs/learning/36-workspace.md)。
- [白板动效](docs/learning/40-board-motion.md)由合成器统一处理。创建、关闭和恢复跟随对象左上方的网格点。更新内容、拖动和每秒刷新不触发入场。过渡像素不发布模型回执和命中图。用 `make test-board-motion` 或 Windows 原生 Zig 跑宿主断言，并用 `tools/cross/motion_test.py` 在临时来宾采样。
- 输入球收起时圆心 (⌊W/2⌋, H−5)，半径 3 VU。直接与下层画面混合。输入框、短回答和展开面板按需悬浮。不能给底部预扣整行或触发 App 改尺寸。优先把关键控件放在球外，允许视图铺到下沿。按显示顺序反向命中，圆角外和透明处交回下层，确认对话框仍独占输入。
- 修改几何时核对模型提示、上下文、发现与校验、预算、吸附、实际像素、命中、结果核验及表面最大化。用 [独立 UTM 预览与回归](docs/learning/29-canvas-overlay.md) 验证，不复用用户的运行会话和对象盘。

## 已批准 · 上下文与动态重排

**用户已批准 C1 至 C4，v0.0.6 自适应会话已接入首版。** 先读[运行方式与验收边界](docs/learning/25-context-planning.md)和[四项选择及东京案例](docs/canvas-planning.md)。只有已经接入的本地机制和[运行契约](docs/canvas-0.2-runtime.md)可作为现有接口。当前默认入口已接入[进程内 MCP](docs/learning/37-mcp.md)。系统和应用工具通过统一目录进入模型请求，保持 Canvas 的写帧核验、授权和拒绝后原范围修复。新增能力要检查实际目录、参数、撤权和失效，运行 `make test-mcp` 或 Windows 来宾测试 `.\AIOS.cmd test-mcp all`。[窗口关闭回归](docs/learning/38-selective-close.md)同时检查连续读取、点击待答提示、核验后重写和重复提问。`aios.canvas_policy=staged` 仅供旧分阶段回归，不代表默认入口的验收。

- C1　[Context Engine 0.1](docs/context-engine.md) 承担 L4 逻辑职责，首版由来宾图形进程的会话实例持有。每次生成前重新核对用途、目标、授权和整条消息链。K 或串口控制新增摘要的共享，默认关闭。任务、事件和偏好仅在内存中。原有普通问答历史与显式工具授权分开。区分本机读取、本地推理、外发、视图重排与业务执行。上下文变化不会自动触发推理。
- C2　[Layout Engine 0.2](docs/canvas-planning.md#动态重排) 分开计算连续空位与资源预算。默认额外辅助合计不超过三分之一，直接回应当前需求时最多半区。自动排版优先原位，保留固定、手动摆放、焦点和输入。最多自动挪动一个获准的同任务辅助根，位移合计不超过 12 VU。其他任务须通过 G 预览并确认。整批提交，撤销遇到后续变化时整批拒绝。
- C3　[Presentation Planning](docs/canvas-planning.md#呈现计划) 由 L5 确定目标、锚点、关系和降级方式。L6 保有测量、碰撞、试绘、写帧和输入权。继续允许自由组合原子图元和 Prefab，不能用预写整卡代替模型决策。
- C4　[Result Verification](docs/result-verification.md) 按目标分别核对工具回执、提交、可见帧、命中及业务结果。东京案例中 `last_commits=0`，模型仍声称地图已显示。旧帧修订相等、模型自述和 HTTP 200 均不足以证明完成。不得借恢复重放成功操作。
- 自适应会话先对整批函数名核对当轮实际开放的工具，再派发。完全相同的问题满足原目标、场景和输入未改变等复用条件时，在本机重查帧和命中，不能重新申请绘制。原问题复用与主动刷新、显式编辑、补充另一份内容分别处理。用户确认的预览另记实际回执。

回归新增 `make test-planning`、`make test-assist` 和 `make test-context-guest`。前者已并入宿主测试，后者已并入 `make test-cloud`。真实模型验收只输入自然语言，不能以宿主事务夹具或旧兼容回归代替。单题授权用 `python3 -B tools/utm-canvas02.py share-once`，只分享本次获准的测试数据。核对 `context`、`status`、`inspect` 和实际屏幕。撤权不会撤回已发送的数据。

## 路线和近期范围

| 阶段 | 交付目标 |
| --- | --- |
| 0 | 工程、开发环境、架构和验收基线 |
| 1 | 自编译内核、Buildroot 根文件系统、BusyBox init、C++ Core 和串口 Shell |
| 2 | Core 的 IPC、事件总线、对象系统、能力注册与权限 |
| 3 | 云端 API、AI Shell、工具调用 |
| 4 | Living Canvas、VU 布局、图元与 Prefab 组合、适时可视化与连续交互 |
| 5 | 第三方软件开发框架，首个自带 App Orbit，随后推进 Bubble、Timeline、Lens、Paper、Atlas、Pulse 与跨 App 组合 |
| 6 | 语音、多模态、长期记忆、主动交互 |
| 7 | 本地模型、内核优化、实体 PC 与 ARM 嵌入式设备 |

v0.0.1 First Boot 只覆盖阶段 0 和 1。macOS 主机上使用隔离 Linux 环境构建，Apple Silicon 优先 ARM64 和 HVF，Intel 优先 x86_64。目标运行在 QEMU 虚拟机内，先验证串口启动和交互。此版无需图形、云端调用或本地模型。验收必须在真实启动输出中看到 `Welcome to AIOS v0.0.1` 和 `AIOS >`，并验证命令响应。

## 当前基线 · v0.0.6 Canvas Protocol 0.2

- 使用独立的 **AIOS Canvas 0.2**，执行 `make utm02` 前先正常关机。只更新本项目的 `out/AIOS-Canvas02.utm` 启动文件，保留配置、UUID 和独立对象盘。不要用 `make utm` 或 `make canvas` 更新这台机器，也不要覆盖此前五个包。
- 两个串口均为 PTTY。第一串口通过 `python3 tools/utm-canvas02.py inspect` 读取公开状态。新启动、场景为空且场景、视口、目录修订为 0、1、1 时用 `make dial02`。第二串口只供运行时注入，`make connect02` 会开启云端，验收默认不调用。执行 `python3 -B tools/utm-connect.py --canvas02 --check` 仅检查握手。
- 用户要求的指针时钟必须用当次提交的点、线、圆、矩形、文字和独立控件组合。禁止调用专用时钟卡片。来宾只认识通用图元、状态、事件和时间源。不要把宿主测试输入内置到系统或默认首页。检查提交回执、实际像素、开关、复位和断开推理后走时。
- [真实 DeepSeek 验收](docs/learning/21-deepseek-live.md)用 `python3 tools/utm-canvas02.py ask '自然语言需求'` 只转发文本。禁用预写卡片的场景先核对 `Presentation::Compose` 的触发条件和本地校验。不要用 `make dial02`、JSON 文件、脚本构造或重放绘制请求代替真实推理。只在用户授权后启用云端，按任务控制费用，完成后关闭并核对 `key=missing`。
- 会话层已取消每题累计模型请求与工具调用次数限制。保留 120 秒整题期限、用户取消、重复批次检测和单次响应预算。用 `python3 -B tools/test-tool-chain.py` 在临时 QEMU 做长链回归，详见[学习记录 22](docs/learning/22-tool-chain.md)。
- [自然触发、视觉与布局自检](docs/living-canvas-layout-proposal.md)四项已获批准。联网自适应会话默认只开放 0.2 自由组合，禁止退回整卡。简答可以不画，暂停与明确拒绝优先。L6 度量真实字形、限制主动占地、试绘后原子提交，按成功写帧更新命中区。参见[运行契约](docs/canvas-0.2-runtime.md)与[实测对照](docs/learning/23-adaptive-canvas.md)。只读回归用 `make test-assist`。验收自动绘制必须只输入用户目标，不能点名 UI、控件或工具。
- [异常恢复与防重放](docs/learning/24-stream-recovery.md)按题隔离。绘制参数单个 32 KiB，每批合计 64 KiB。保留临时定义 8 KiB 和原有授权边界。提交前限一次受控续问，禁用已尝试过的工具并预检整批。提交成功后仅在本地报告收尾异常。只保留脱敏计数和固定码，禁止记录原始流、内部思考、密钥和工具参数。用 `make test-recovery` 做只读回归，明确区分真实异常与受信串口 `verify-recovery` 主动省略结束标记的实验。
- AI 只能定义任务内组件。模型无权安装 App、确认保存或执行任意代码。保存经本地用户预览、确认和 Core 校验，恢复须重新核验依赖和绑定。通用对象和模板分开存放。参见[图元与事件](docs/learning/19-canvas-composition.md)和[预制件](docs/learning/20-prefab.md)。
- 每次跑 `make test`、`make test-render`、`make test-protocol`、`make test-cloud`、`make test-canvas02`。前者含 `make test-composition`。模拟 HTTPS、UTM 本地提交、真实模型决策分别记录。以下 Cloud 的隐私、交互及旧机保护要求继续有效。

## v0.0.5 AIOS Cloud 历史基线

项目所说的“原子绘制操作”指点、线、圆、矩形、文字等图元。区分基础图元、可组合的交互预制件、完整卡片预设与场景树操作。说明能力时分别核对光栅器、运行时和模型入口。v0.0.5 的模型可组合文字、水平分隔线与容器，独立按钮、开关及通用几何图元尚未开放。见[逐项清单](docs/canvas-protocol.md#哪些图元和预制件可以直接组合)。

**主动使用原生交互。** 用户说展示、比较、分步理解、排查或推演时，优先用合适的原生交互配合简短结论，无需用户点名 UI 或工具。只查事实可以直接回答。尊重仅文字、关闭、取消和撤权。按[窗口操作](docs/learning/39-window-actions.md)区分自动排版和指定操作，固定、手动、遮挡及创建来源不能一律禁用操作。Cloud 不保留左下角快捷按钮、演示入口或演示数据工具。旧相机实验仅限独立的历史工作台。时钟与通用选项卡由本地绑定和响应。查阅[可用原子操作](docs/canvas-protocol.md#当前已实现的-ui-原子操作)与[验证方法](docs/learning/18-proactive-canvas.md)。验收要用没有指定工具名的自然问题，分别查模型提交、实际像素和操作结果。

阶段 3.1 至 3.3 使用 **AIOS Cloud**。`make canvas` 只用于已经停止的 `out/AIOS-Cloud.utm`。更新保留配置、UUID 和 `Data/objects.img`，命令行联网机使用独立的 `out/state/cloud.img`。不得覆盖 v0.0.1 至 v0.0.4 的任何虚拟机或数据盘。普通 `make run` 仍为隔离串口机。

- 画布先留白，提问入口是底部小球。点按或 `/` 进入英文输入，按字形宽度扩展，发送或取消后收起。中文从第一串口 `ask` 输入。回答先在小球旁预览，主动展开才占用画布。保留 3 VU 网格吸附、精确字形和点击。UTM 的 USB 枚举顺序不固定，必须按 evdev 能力在降权前打开设备。
- 联网不自动启用推理。历史工具 `make connect` 会向运行中的 AIOS Cloud经独立第二串口加载凭据并开启云端。命令行和终端的行为见 [README](README.md)。禁止打印、复制入仓、提交或打包用户密钥、文本剪辑或内存快照。测试默认用假数据。只有已授权的实际调用才运行 `make test-live`，它可能计费。
- 推理仅经 `IInferenceBackend`。工具申请必须在本地校验，模型按当前授权获取白板清单和操作目录。窗口操作与读取应用私有数据、触发业务操作分别核验。保持会话、授权与后端隔离。`ai off` 撤销、取消并在工作线程退出后清密钥。运行状态、近期历史和偏好由本机统一管理的方向见[待评审提案](docs/context-broker.md)，不能将提案描述为已实现的长期记忆。
- 每次更新跑 `make test`、`make test-render`、`make test-protocol`、`make test-cloud`，区分模拟 HTTPS、`make test-online` 无密钥探测、真实推理和 UTM 窗口交互。学习记录从[网络](docs/learning/14-network.md)到[小球与会话](docs/learning/17-ai-shell.md)。

## v0.0.4 Canvas Protocol 0.1 历史基线

历史入口为 **AIOS Canvas Protocol**。保留 `out/AIOS-Protocol.utm` 及其对象盘。图形进程为 `aios-protocol`，内核参数 `aios.canvas=protocol`。旧版 `aios.canvas=1` 仍可用。

- 协议为进程内 C++ 保留式场景树。工作台在本地组合东京时钟、工作日闹钟与相机预览延迟图。串口 `ask` 只支持有限的离线文本规则。模型、语音和外部应用尚未接入。区分演示推演与真实相机测量，不能把示例绘制或规则匹配写成模型决策验收。
- 用户要求卡片和原生窗口拖动时吸附背景点。工作台以左上角为锚点，间隔 3 VU。预览和落点须一致，保留控件的连续输入及协议 1 VU 的精确定位能力。
- 阶段 3 优先用用户常用的 DeepSeek API 验证兼容后端。来宾当前仅有本地通信，接入前需要单独验证联网和 HTTPS。继续保留离线画布。
- 先读[协议运行时](docs/learning/11-canvas-protocol.md)、[闹钟与权限](docs/learning/12-clock-core.md)、[图形和问答](docs/learning/13-protocol-workbench.md)。`make test-host` 测协议、JSON 适配与 Core，`make test-render` 核对多倍率渲染与吸附，`make test-protocol` 在临时盘跑图形回归。实际 UTM 交互单列。

## v0.0.3 Living Canvas 历史实验

该版本提前验证阶段 4 的本地图形部分，旧入口为 UTM 的 **AIOS Living Canvas**。ARM64 来宾内的 C++ `aios-canvas` 使用 evdev 处理输入，自研光栅器经 fbdev、DRM 和 VirtIO GPU 输出。保留串口诊断。图形进程打开设备后降权至 UID/GID 1000，清单只经 Core 的对象能力写入 `canvas_checks`。清空和重组只改临时视图。

- 保留旧版 `out/AIOS-Canvas.utm`、`out/AIOS.utm`、`out/AIOS-Phase2.utm` 和各自数据盘。严禁用临时试验覆盖用户虚拟机。
- `make test-media` 检查内置媒体，`make test-canvas` 使用临时盘验证真实图形输出、键鼠操作、细节保真与重启。UTM 窗口实测结果与 QEMU 自动化记录分开写。详见[图形链路实验](docs/learning/10-living-canvas.md)。

## v0.0.2 继承的 Core 约束

阶段 2 已在 ARM64 QEMU 与 UTM 的 **AIOS Phase 2** 串口窗口中验证。BusyBox init 分别拉起 root Core 与降权至 UID/GID 1000 的 Shell。IPC 使用本地 Unix 套接字，身份来自内核对端凭据。所有调用走能力注册表和授权检查。事件只通知同 UID 的在线订阅连接，写入确认后发布。按 UID 和键保存最新文本与修订号，断开订阅、清屏或重启不得删除对象。当前没有云端调用。下一阶段以受控的推理接口对接能力调用，沿用 Core 权限边界。

- 旧版虚拟机继续保留。UTM 包内 `Data/objects.img` 与命令行 `out/state/objects.img` 为独立持久数据，清理、重建和测试均不得覆盖。缺盘时不要自动格式化或回退到内存写入。
- `make test-host` 覆盖本地协议与存储。运行 `make test` 和 `make test ACCEL=tcg` 时只使用临时盘。UTM 验收需在 UTM 的实际串口确认，具体过程见 [进度](docs/progress.md)。需要调试时参照 [内核写入实验](docs/learning/09-virtio-ext4.md)。

## 每次开发

1. 阅读 [README](README.md)、[路线与验收](docs/roadmap.md) 和相关进度、决策、学习记录。检查工作区现状，保留已有文件和用户修改。不要更改宿主机启动配置或操作物理磁盘。
2. 底层和服务优先 C/C++，算法验证、自动化和开发工具可用 Python。代码与代码注释使用英文，技术文档使用中文。保持模块边界清晰，接口可扩展。
3. 固定依赖版本，记录来源和校验信息。构建步骤写成可重复执行的脚本，维护 `make setup`、`make build`、`make run`、`make debug`、`make test`、`make clean` 入口。清理范围限于项目可再生的产物。
4. 实际编译并测试受影响的路径。区分宿主测试、目标构建和虚拟机启动。记录命令、环境、结果及阻塞项，未执行或未通过的验收项如实标注。
5. 同步维护架构、进度、技术决策和阶段验收标准。每完成重要模块，在 `docs/learning/` 记录原理、系统调用、对应内核版本的源码路径和函数、数据流、可复现实验与调试方法。长期约束变更时同步本文件。

进一步阅读 [产品愿景](docs/vision.md) 和 [系统架构](docs/architecture.md)。
