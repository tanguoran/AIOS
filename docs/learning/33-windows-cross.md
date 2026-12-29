# 33 · 在 Windows 上交叉编译和调试两套 AIOS 虚拟机

> 只想体验桌面？请使用[便携 UEFI 预览版](58-uefi.md)与虚拟机内的密钥设置。本文的 `release` 和 `orbit-release` 生成开发自测包，使用宿主直启内核、独立数据盘和可选的宿主密钥通道。

## 打开虚拟机

**整理白板**　点顶栏「整理」或按 `F8`，点旁边的箭头或按 `Ctrl+F8` 选择方式，按 `Shift+F8` 撤销。测试脚本 `.\AIOS.cmd test-arrange all` 使用独立临时盘，须先构建两套 Linux 应用环境。见[按需整理与验收](60-arrange.md)。

**语音、搜索与附件**　当前开发镜像支持[长按输入球、自动朗读与单文件提问](59-grid-and-media.md)。声音程序随两套架构的镜像打包，无需在 Windows 安装朗读服务。云端开启后，`F6` 的“个人 AI”分组可以关闭搜索或朗读。`.\AIOS.cmd test-media all` 用私有测试声轨和模拟端点，`.\AIOS.cmd test-grid all` 检查不同分辨率的卡片外框。

**独立文件卷**　[初始化、调用链和故障验证](../file-service.md)说明每个架构和配置如何配对。`.\AIOS.cmd test-files all` 只用断网临时机。启动器不会自动改变已有对象盘。F5 → [我的文件](53-folder-cards.md) 打开用户根。`.\AIOS.cmd test-folders all` 核对导航、多卡筛选与重启。模型文件工具尚未开放。

**键盘与输入法**　开机为英文。顶栏 EN 或 Ctrl+Space 轮换中文全拼、日语罗马字和英文。Ctrl+C、Ctrl+X、Ctrl+V 在来宾内跨应用共享纯文本，宿主剪贴板独立。首次构建会缓存按[清单](../../tools/ime-data.lock)锁定的词典数据。离线输入、切换窗口、快捷键与回归命令见[学习记录 52](52-input.md)。

**实体键盘**　AIOS 目前采用美式主键区布局。点入 Memo，顶栏显示 EN 时，按住左 Shift 依次按 1、2、3，松开再按 2，预期是 `!@#2`。Windows 版启动器只在 QEMU 图形窗口隔离宿主输入法，不修改 Windows 默认输入法。请使用原来的启动脚本，保留镜像旁的 `aios-gtk-keyboard.dll`。升级后要先让旧 QEMU 进程退出，来宾内重启不会重新加载 Windows 模块。详见[检查 Shift](52-input.md#在-windows-检查-shift)。

**Linux 原生应用实验**　用 `.\AIOS.cmd linux-build all` 构建。双击 [x86-64 联网版](../../AIOS-Linux-Online.cmd)或 [ARM64 联网版](../../AIOS-Linux-Online-ARM64.cmd)，按 F7 展开程序坞。微信数据盘、Orbit WA、DeepSeek、硬件加速和拖动回归见[学习记录 51](51-linux-online.md)。原 [x86-64 离线版](../../AIOS-Linux.cmd)和 [ARM64 离线版](../../AIOS-Linux-ARM64.cmd)保留，离线窗口管理实测见[学习记录 50](50-linux-apps.md)。

已搭建的电脑双击仓库根目录的 **AIOS.cmd**。默认使用 x86-64。已配置 DeepSeek 且已构建 Orbit 时进入 WA，顶栏下方左上角显示空地址框。未配置一键连接时默认进入离线基础版。两者分别恢复上次留在各自白板上的内容卡片。按 H 看帮助，点击底部小球或按 / 展开输入，Esc 收起。需要体验可以直接操作的图解时，选下方的 protocol 工作台，用 D 展开明细、方向键调整等待时间、A 设置闹钟。关机请点右上角电源并确认，等 QEMU 退出再启动同一架构。

在 Windows 项目根目录打开 PowerShell。首次部署到其他电脑需要 Windows x64、7-Zip、系统 curl.exe、tar.exe 和 certutil.exe，以及联网获取依赖的条件。普通运行使用项目内的便携 Python，无需系统 Python、WSL、Docker 或更改系统启动项。

| 操作 | 命令 |
| --- | --- |
| 初始化工具，已有环境无需重复执行 | `.\AIOS.cmd setup` |
| 从相同源码编译两套镜像 | `.\AIOS.cmd build all` |
| 日常启动，沿用本机的云端设置 | `.\AIOS.cmd` |
| 临时离线，不读密钥 | `.\AIOS.cmd run` |
| 单独构建 ARM64 | `.\AIOS.cmd build aarch64` |
| 运行 ARM64 图形来宾 | `.\AIOS.cmd run aarch64` |
| 显式开启用户态 NAT 与串口，仍不注入密钥 | `.\AIOS.cmd run x86_64 --network --terminal` |
| 启动离线交互工作台 | `.\AIOS.cmd run x86_64 --mode protocol` |
| 同时保留 PowerShell 串口输入 | `.\AIOS.cmd run x86_64 --terminal` |
| 只开串口 | `.\AIOS.cmd run aarch64 --mode serial` |
| 运行早期照片、视频实验 | `.\AIOS.cmd run x86_64 --mode 1` |
| 临时盘双架构回归 | `.\AIOS.cmd test all` |
| 在 Core 的 main 处停下 | `.\AIOS.cmd debug x86_64` |
| 在 ARM64 画布进程 main 处停下 | `.\AIOS.cmd debug aarch64 aios-protocol` |
| 在独立文件服务打开临时目录库前停下 | `.\AIOS.cmd debug x86_64 aios-files` |
| 在临时卷试用两张同步的文件夹卡片，退出丢弃改动 | `.\AIOS.cmd run-folders` 或 `.\AIOS.cmd run-folders aarch64` |
| 验证两个架构的文件服务断点和调用栈 | `.\AIOS.cmd check-debug all aios-files` |
| 自动核验两个架构的调试器 | `.\AIOS.cmd check-debug all` |
| 依次构建、测试、打包 | `.\AIOS.cmd release all` |

### 在 Windows 安装应用和打开终端

[来宾实测与限制](55-open-apps-terminal.md)适用于常规 WA 和 Linux 联网版。两者复用 `.\AIOS.cmd linux-build all` 生成的只读环境，安装的软件及其用户目录随各入口的[配对文件卷](../file-service.md#在开发机上启用)保存。按 **F5 → 我的文件 → 下载** 打开安装包，按 **F7** 管理应用。按 **Ctrl+Alt+T** 打开可联网的 Bash。已开启的虚拟机需正常关机后重新启动才能切换镜像。

### 在 Windows 使用 Orbit

**直接浏览网页**。双击根目录的 **AIOS-Orbit.cmd**（x86-64）或 **AIOS-Orbit-ARM64.cmd**（ARM64）。点顶栏下方左上角的空地址框，输入 `www.kernel.org`，按 Enter 或点箭头。拖动左侧六个点可移动地址框。按 F1 展开空白浏览器后可用 **Ctrl+L** 编辑完整地址栏，支持搜索词。F2 收起，F1 恢复。点 × 直接结束会话，在原窗口左上角留下空地址框。浏览器保留单标签、用户手势下的同窗跳转、中文字体和媒体播放。网页只接受公共域名的 HTTPS 443。手动浏览不需要模型或密钥。

**让 AI 打开网页**。已完成一键配置并构建 Orbit 时，双击 **AIOS.cmd** 或 **AIOS-DeepSeek.cmd** 使用与 Mac 日常机对应的 WA。等云端启用，按 / 后输入 `open www.kernel.org in orbit` 并回车。开机地址框也可接收获准的浏览请求，浏览器展开后默认使用日常导航栏。仅调整控件不会导航。用户主动提问可能计费。未配置云端时 **AIOS.cmd** 继续启动基础离线画布。显式 `.\AIOS.cmd run --base --deepseek` 可继续在原基础盘上使用云端。

**[恢复内容卡片](49-desktop-restore.md)**　正常关机后用原架构、原模式启动，原生 Canvas、纯展示 WebView 和已绑定对象的卡片自动恢复。设置面板下次按 F6 打开。Orbit 每次回到左上角，不恢复网页、历史或输入。W、WA、WB 和基础版使用不同对象盘。

**让 AI 生成 WebView 卡片**　同一台 WA 或 WB 中点输入球，请它做一张可以勾选的步骤卡和一个倒计时。勾选、拖动后可以指着同一张卡追问。绑定的备忘录、清单文字和勾选自动写入当前来宾对象盘。关闭后按 F3 恢复最近关闭的已保存视图，运行中的计时器跨关窗和重启继续走。删除需在系统弹窗单独确认。详见[个人对象实测](46-personal-core.md)。模型可直接编写 HTML、CSS 与 SVG，旧元素声明保持可用。复现命令、数据边界和验收截图见[记录 43](43-ai-web-cards.md)和[记录 44](44-html-cards.md)。`.\AIOS.cmd test-mcp all` 含动态卡片模拟回归。`.\AIOS.cmd test-cards all` 含无盘契约测试与 P0 固定十卡实验。

**在基础镜像调试系统服务**　`.\AIOS.cmd run --base --terminal` 启动带串口的离线画布。在 `AIOS >` 试 `objects create timer 600`、`objects list`、`objects info KEY`。把 `KEY` 换成本机输出的对象键。`.\AIOS.cmd test all` 使用临时盘检查无模型重启，`.\.cache\win\python\python.exe -B -X utf8 tools/cross/personal_test.py all` 用回环 HTTPS 检查基础镜像的进程内 MCP。两个测试均不读取日常盘和真实凭据。

**集中验证持久化**　在构建两种镜像后，`.\AIOS.cmd test-objects all` 会依次验证基础版无卡片的增改、A 模式旧存档导入、WA/WB 模拟云端编辑和重启。只验证日常架构、指定一种交互配置可运行 `.\AIOS.cmd test-objects x86_64 --mode WA`。所有磁盘是临时的。

**验证日历、时间与其他本地服务**　先分别执行 `.\AIOS.cmd build all` 和 `.\AIOS.cmd orbit-build all`。再运行 `.\AIOS.cmd test-services all`。也可指定 `.\AIOS.cmd test-services x86_64 --mode WA`。可单独用 `.\AIOS.cmd test-projection all` 检查五种连接与授权故障，构建后如有代码变化要先重建 Orbit。来宾内 `F4` 打开提醒和月历，`F5` 查看与搜索资料。有时区的输入、改期后同卡刷新及后台调度见[记录 47](47-local-services.md)。

**与 Mac 共用的 C++ 断言**　执行 `.\AIOS.cmd build all` 后，在 Windows 上运行 `.\AIOS.cmd test-shared all`。也可以把 `all` 换成 `x86_64` 或 `aarch64`。[入口与测试清单](../../tools/cross/guest_checks.py)从同一份源文件构建 16 个测试程序，保持断言开启。每种架构用一个无盘、无网络的 Linux 来宾依次执行，检查每个程序退出状态与整组完成标志。失败时看 `build/cross/shared-x86_64.log` 或 `build/cross/shared-aarch64.log` 的 `RUN` 和 `OK`。该入口覆盖对象存储、协议和场景、MCP、上下文、规划与 Agent、推理流、Prefab、结果核验、绘制、命中和动效。图形交互、服务重启、Mac 宿主和 UTM 仍分别验证。

**让 AI 设计 Orbit 界面**　用 **AIOS.cmd** 进入 WA，保持 Orbit 可见，按 / 依次单独输入下列问题。首次可直接从空白页开始。网页导航需要单独授权，重排不会刷新网页。B/WB 可以自由放置预绑定的页面、地址栏或导航栏，也能加装饰和分组。详见[原生 Canvas 和验收](35-native-canvas.md)。

1. 请把 Orbit 的地址栏放到底部，后退和刷新做成左侧独立的蓝色圆按钮，尽量把空间留给网页。
2. 只把左侧按钮改为青色方形，其他位置保持不变。
3. 只保留网页，隐藏所有导航控件。
4. 恢复 Orbit 的紧凑导航预制件。
5. 使用地址栏预制件，在网页左下角悬浮一个圆形后退按钮，右下角放刷新按钮。

调试时看 `ai orbit status`。核对 `layout`、`order`、`bound` 和 `displayed`，并确认重排没有增加 `actions` 或更换 `document`。常规模式的纯布局请求通过 `canvas_layout` 提交，可在失败时修正，最多提交成功一次，模型收到提交结果和已显示的实际状态后再作答。网页可能因可用宽度改变而自行重新排版。

| 用途 | 在项目根目录运行 |
| --- | --- |
| 首次构建或更新 Orbit，两种架构 | `.\AIOS.cmd orbit-build all` |
| 手动浏览，使用本机保存的分辨率 | `.\AIOS.cmd run x86_64 --orbit W` |
| ARM64 手动浏览，单次指定分辨率 | `.\AIOS.cmd run aarch64 --orbit W --resolution 1920x1080` |
| ARM64 接入 DeepSeek，常规 A 布局 | `.\AIOS.cmd run aarch64 --orbit WA --deepseek` |
| 预绑定导航栏 B | `.\AIOS.cmd run x86_64 --orbit WB --deepseek` |
| 外置控件实验，单独的对象盘 | `.\AIOS.cmd run x86_64 --orbit WA --scene --deepseek` |
| 本地受控网页，带调试串口 | `.\AIOS.cmd run aarch64 --orbit C --terminal` |
| 离线交互、沙箱、进程回收 | `.\AIOS.cmd orbit-test all` |
| 临时测试站、视频、虚拟音轨 | `.\AIOS.cmd orbit-test-media all` |
| [Orbit 下载](54-orbit-downloads.md)、另存为、重名、取消和关机读回 | `.\AIOS.cmd test-downloads all`，加 `--linux` 复验 Linux 兼容镜像 |
| 单独联网下载项目固定版 SQLite 源码包，离线逐字节比对 | `.\AIOS.cmd test-downloads all --web`，Linux 联网版另加 `--linux` |
| 额外检查 WebM 的 VP9 和 Opus | `.\.cache\win\python\python.exe -B -X utf8 tools/cross/orbit_media_test.py all --webm --audio` |
| 主动联网，测试真实 HTTPS 和 WA/WB 启动边界 | `.\AIOS.cmd orbit-test-web all` |
| 构建、离线交互、媒体验收和生成两个 Orbit ZIP | `.\AIOS.cmd orbit-release all` |

以上命令中的 `all` 可换为 `x86_64` 或 `aarch64`。新电脑先运行 `.\AIOS.cmd setup`。基础版与 Orbit 各有独立的构建和发布入口。先执行 `build all` 可同时保留显式离线入口。日常启动读取当前镜像，更新时待旧窗口正常关机再重开。Orbit 使用 `out/cross/state/<架构>/orbit/<模式>/objects.img`，外置控件用 `WA-scene`。初次进入新模式会看到空的对象盘，原盘仍在 `out/cross/state/<架构>/objects.img`，用 `.\AIOS.cmd run` 返回。两台电脑不交换对象盘、浏览数据或密钥。

W 和 C 都由独立 Orbit 客户端提供手动界面。WA、WB 和对应的本地模式 A、B 通过 Canvas 接入，A 可自由组合页面、导航控件和预制件，B 可安排预绑定组件和装饰。三种模式共用 Canvas 绘制与输入。仅 WA 可加 `--scene` 做单页外置控件实验。C、A、B 的浏览服务只能访问隔离的来宾测试站。W、WA、WB 通过来宾代理访问公网。使用 `--terminal` 时输入 `ai orbit status` 查看服务状态，自动密钥通道与调试或终端参数互斥。

### 白板和 Orbit 的操作

- 顶栏保留给系统。空白处没有快捷操作。点 Orbit 标题栏的方框铺满下方工作区，再点重叠方框还原。右下角可拖动调整大小，输入球留在底部中央。
- 移入普通卡片或选中它，点角上的 × 关闭当前视图。已保存的数据保留。固定可阻止自动挪动，也可以明确让 AI 关闭该卡片。
- Orbit 的减号或 F2 保留网页、输入和历史。用顶栏的 Orbit 或 F1 恢复。点 × 或让 AI 执行 `close orbit` 都会[直接结束会话](40-board-motion.md)，不弹确认框。清空原网页、未提交的输入和历史后，原位置留下可拖动的空地址框。输入有效网址后可启动新会话，沿用原控件布局。尚未绑定布局时使用日常版。小地址框不接收搜索词。
- 在已连接模型的 WA 或 WB 里，可试 `Use the daily preset in Orbit`、`Switch Orbit to compact`、`Use the reading preset in Orbit`。阅读版用 Enter 提交网址。AI 可选用 `app/orbit/NavigationBar@2.0.0` 的 `daily`、`compact` 或 `reading`，也可按模式组合独立控件。`--scene` 外置控件实验沿用所选分辨率，使用独立的绝对坐标契约。

### Orbit 构建与验证

1. 项目便携 Python 读取 `tools/cross/orbit-amd64.lock` 和 `orbit-arm64.lock`。软件包来自 Debian 官方 HTTPS 索引，按固定 SHA-256 校验。两个架构共用缓存，锁定 WPE WebKit 2.54.5-1。首轮核对了索引摘要，未独立验证 OpenPGP 签名。若 Debian 滚动仓库已移除某一版本，恢复与锁中摘要一致的归档或重新审核依赖。禁止跳过校验。
2. `orbit_compile.py` 用 Zig 和 musl 构建静态 Core、画布、Orbit、启动器、测试站和代理。`orbit_root.py` 提取开发头文件与库，`orbit_web.py` 编译 glibc 版 `web-runtime`，检查 ELF 目标及加载器。Windows 和 Mac 共用 `src/native_*` 的场景、输入和绘制，以及 `orbit/` 的浏览、端口和 WebKit 源码。
3. `orbit_disk.py` 在临时 QEMU 中格式化新建的 1 GiB 空白文件，由相应架构来宾解包、创建 Linux 链接并生成 GLib schema 缓存。只读卷含 GStreamer 核心插件和 34 个媒体插件。启动时对象盘为 vda，只读 ORBITWEB 为 vdb。使用 2 个虚拟 CPU、3 GiB 来宾内存及 VirtIO Sound 单路播放。WebKit 运行在独立的用户、网络和挂载环境中，只暴露播放设备。未配置麦克风和摄像头。
4. 离线回归在临时对象盘启动同一套程序，用 QMP 操作指针键盘并核对帧缓冲、沙箱和退出状态。媒体测试只在临时 initramfs 加入测试站。公网测试在内存中比较网页像素。另用 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/test_deepseek_vm.py --orbit WA` 验证随机值握手、无自动导航和清除。真实模型、实际扬声器听感和 Mac UTM 分开验收。

排查时先查 `build/cross/<架构>/orbit/web-assemble.log`，再看 `build/logs/orbit-<架构>-C/orbit-serial.log`。Linux 6.18 的 `fs/namespace.c` 处理 mount，`kernel/nsproxy.c` 中的 unshare_nsproxy_namespaces 建立独立命名空间，`sound/virtio/virtio_card.c` 中的 virtsnd_probe 注册声卡。来宾 `orbit/launch.cpp` 挂载浏览卷并降权，`orbit/engine.cpp` 接收共享内存帧，再由 `orbit/host.cpp` 合成。先看 `Orbit WPE started`，点击后确认 `document` 前进并核对实际画面。第一帧可能仍是白色。遇到播放错误，结合媒体测试中的真实帧变化、暂停、恢复及 guest-output.wav 检查。

Windows Orbit 将已启用的 VirtIO 磁盘、随机数、音频、网络和密钥串口设备设置为 `ioeventfd=off`，以降低 QEMU 在快速关机时遇到无效句柄的风险。定位异常时同时核对 `Requesting system poweroff`、`reboot: Power down` 和 QEMU 退出码。若反复遇到错误，先用临时盘复测，不要格式化原盘。

**提示“QEMU 无法初始化 SDL 音频”**　这表示虚拟机进程在准备音频时已退出。先检查 Windows 音频服务和默认设备。如果设置过 SDL_AUDIODRIVER 或 SDL_AUDIO_DRIVER，请在当前终端取消无效的驱动覆盖，再从同一终端正常启动。该报错可以通过给不挂盘的测试机指定不存在的音频驱动复现。仅缺少物理麦克风时，不一定会出现同样的错误。

**Windows 没有麦克风时窗口一闪即退**　旧版 QEMU 参数 `dsound,id=sound` 会初始化 DirectSoundCapture。本机仅有播放设备时，QEMU 在内核启动前就退出，一键入口随后报告未收到 DeepSeek 就绪信号。当前 Windows 入口使用 SDL。带语音的开发配置和新生成的联网镜像启动脚本使用 `sdl,in.voices=1,id=sound`，虚拟声卡为 `streams=3`。只有用户长按输入球才开始录音。离线浏览配置保留 `sdl,in.voices=0,id=sound` 一路播放。用 `qemu-system-x86_64.exe -audiodev help` 可检查本机 QEMU 是否包含 SDL。旧下载包遇到同样的问题时，可在解压后的 `Start-AIOS.cmd` 副本里把旧的 `dsound,id=sound` 换成 `sdl,in.voices=0,id=sound` 来恢复播放。旧镜像不包含语音服务。无需更换密钥或重建数据盘。

**Linux 运行环境过期**　`Stale Linux guest` 表示 Linux 应用启动文件或只读卷与当前构建不匹配。普通 WA 会跳过这套应用环境，仍可单独启动白板。正常关机后运行 `.\AIOS.cmd linux-build x86_64`，再打开 `AIOS.cmd`。ARM64 对应 `aarch64`。看到 `Linux | Ctrl+Alt+T` 说明已复用 Linux 运行环境。

### 输入响应和硬件加速

在 Windows x64 主机日常运行 x86-64 来宾时，启动器用 `q35,accel=whpx:tcg` 优先尝试 Windows Hypervisor Platform。初始化失败时 QEMU 可在同一次启动内改用 TCG。ARM64 来宾、GDB 调试及常规自动回归沿用 TCG。启动器无需更改 Windows 功能、BIOS 或引导配置。要用软件模拟对照，执行 `.\AIOS.cmd run --orbit W --tcg`。若窗口已打开，请在 AIOS 右上角正常关机再重新启动。

输入经过 Linux 6.18 的 `drivers/input/evdev.c`、`evdev_read`、`src/display.cpp` 和 `src/protocol_main.cpp`。按键到达时 poll 即可返回。旧路径会为按键松开和仍未更新的浏览表面绘制整帧。1920×1080 下单次写入约 7.91 MiB。新路径按顺序处理同一次 evdev 读取中的连续草稿编辑，一次绘制结果。遇到回车、Esc、修饰键和指针事件会结束合并。网页仍收到按下、释放和移动事件。WebKit 或控件发生可见变化后再合成。原有帧写入成功后才更新命中区域的规则不变。

在项目根目录运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/input_latency.py x86_64`，加 `--tcg` 用软件模拟对照，换 `aarch64` 检查 ARM64。测试使用本机分配量、临时盘和离线 A/C 模式，读取 QMP 的实际加速器并在内存中比较 1080p 输入区像素。快速输入的 11 个字符间隔约 12 ms，计时包含发送和抓取画面的时间。结果不含物理键盘、GTK 窗口或显示器的延迟，也不含模型回复时间。

### 拖动后核对白板上的窗口

确认顶栏显示「云端开启」，按 F1 展开浏览器，拖动 Orbit 标题栏后松手，点输入球，输入 `what is on whiteboard` 或 `Where is Orbit?`。按 F2 收起后再问，按 F1 恢复后再问。也可以在调试串口输入 `ask 白板上有什么？`。每次提交都会请求模型，重复提问也可能计费。仅拖动、收起、恢复或刷新画面不会触发模型请求。

每一题先请求模型作出决策。需要更多信息时，模型可用 `retrieve` 检索已显示的控件类型与数量、工具用法、获准的任务回执。用 `ai status` 查看 `action`、`decisions`、`retrievals`、`docs` 和 `corrected`。查看 `last_commits` 判断是否写入，`last_requests` 包含决策、执行和收尾。只读检查可以有工具调用并保持零写入。

官方 DeepSeek Flash 入口在决策、工具和最终答复中显式开启[高强度思考](https://api-docs.deepseek.com/zh-cn/guides/thinking_mode/)。`ai status` 中的 `thinking=enabled reasoning_effort=high` 表示客户端请求的设置。自定义服务保留自己的默认配置。推理内容只用于本题工具链，不展示、不写入诊断和后续对话。

允许共享白板时，模型选择动作和执行自动排版前可读到 `board.fit`。其中 `stationary_vu` 表示不移动已有窗口时能容纳的具体宽高组合，`body_rows` 和 `body_cjk_per_row` 估计普通单列卡片的行数和每行汉字数。模型可用 `canvas_inspect` 的 `draft` 提交候选节点只读试排，检查各子项高度和超出的 VU 数。真正写入仍须通过权限、当前版本、排版、试绘与显示核验。

默认无需按 K。普通问答每轮请求都从最近成功显示的帧生成 `board.windows`，列出窗口的公开静态标题、类型、位置、尺寸，以及选中、手动摆放、固定和遮挡等状态。坐标原点在白板左上角，单位为 VU。默认 MCP 入口按已显示的 Orbit 外框提供窗口状态和可用动作，即使尚未加载网页或安装工具栏。C/W 自主窗口的内部状态保持私有。清单不包含网址、网页、截图、输入草稿、卡片正文或动态数值。专用浏览器布局请求使用窗口几何，不带其他窗口的标题。

默认自适应会话中，模型先用窗口引用选定编辑范围，再用 `canvas_inspect` 取得当前帧节点的临时编号。只有带 `edit_target` 的窗口能在该次提交中改动。可明确选择固定或拖动过的卡片。`manual` 和 `pinned` 限制自动排版，`editable` 表示可编辑。串口调试命令 `ai canvas inspect` 不带本轮授权，手动摆放的窗口仍会列在 `occupied` 中。画面尚未写出、窗口私有或摘要超过预算时，清单标记为不完整。只有画面已核实、清单完整且没有可见窗口时，模型才有依据说白板为空。

把一张只写着 hi 的小卡片拖到底部，再输入 `change hi to yo`，检查原卡片的文字和位置。如果卡片仍写着 hi，可输入 `remove that hi`。也可以先点选卡片，看到顶栏显示「已选中窗口」后，点输入球说 `remove this one`。点击白板空白处或切到 Orbit 会取消之前的选择。点名文字时，来宾只发送它与当前问题的匹配序号，不抄送整张卡片的正文。

在源码仓库运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all --edit-only`，用临时盘和本机模拟服务检查上述路径、改标题、走时、过期编号和批量提交。测试会让输入栏盖住卡片，模拟真实键盘回车，并在提交和关闭后核对白板清单与画面像素。

按 K 可查看接收方，额外共享下一题或当前任务的相关布局和任务摘要。「撤销共享」会中止当前生成、清除相关历史、停发白板清单并禁用画布工具。已发送的信息无法收回。串口 `ai context default` 可恢复默认策略。

要关闭标题为 MEMO 的单个窗口，输入 `remove memo` 或 `移除 MEMO`。有多个同名窗口时可以明确说 `remove all memos`。试用批处理时，可以输入 `show me two clocks`，拖动其中一个，再输入 `remove all clocks` 或 `移除所有时钟`。模型通过 `canvas_dismiss` 批量关闭指定的卡片，包括拖动或固定过的卡片。Orbit 单独关闭，可对它调用 `canvas_window`，也可单独将它的引用交给 `canvas_dismiss`。关闭会丢弃未保存的窗口内容，已保存的对象保留。

如果白板上有一张标题为“青椒肉丝”的菜谱和一张 Memo，可以直接输入 `remove the recipe`，无需点选或按 K。模型根据公开标题跨语言选择一个窗口。多个菜谱难以区分时，可点选目标后输入 `remove this one`。在源码仓库运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all --recipe-only`，使用本机模拟服务检查七个开关、键盘输入、只关闭目标以及拒绝过期和多余引用。

在串口用 `ai status` 查看结果。关闭 Orbit 后检查 `window_op=close window_result=committed window_state=collapsed`。两个时钟一同关闭后应有 `last_commits=1 dismissed_count=2 dismissal=verified` 这三项。系统先复核整批目标，再检查新帧、场景和命中区。模型只返回文字、漏掉目标、使用过期引用或混入未授权目标时，窗口保持原样。

模型可以在同一个 `canvas_apply` 内新建多个独立窗口，最多 8 项操作，受 24 个公开节点和画布剩余面积限制。新窗口按顺序避让，整批试绘失败就保留原画面。一次批量新建不能夹带对旧窗口的操作。在源码仓库执行 `tools/cross/context_test.py all --dismiss-only` 可单独验证批量关闭与新建，使用下文的便携 Python 和临时测试环境。

调试时用 `ai orbit status`、`ai canvas inspect` 核对外框。用 `ai context status`、`ai layout list` 核对选择和手动保护。用 `ai status` 查看上轮请求数。运行 `.\AIOS.cmd orbit-test all` 验证离线窗口交互、未连接提示和零模型请求。上一节的 `input_latency.py` 还会在 1920×1080 下检查拖动后内容尺寸和地址栏输入。

在源码仓库运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all`。需要本机 OpenSSL。临时 WA 来宾会向本机 HTTPS 服务提交合成问题，用临时证书和随机测试值逐次核对请求，覆盖重复提问、拖动、收起与恢复、正文过滤、授权到期与撤销、工具执行前后的状态。测试不调用真实模型。

### 验证白板上的自定义绘图

正常关机后用 `AIOS.cmd` 启动新镜像。确认云端开启，在 Orbit 旁边留一些空间，向小球输入 `show me a clock`。观察时间是否持续变化。要看指针，可以明确说 `show me an analog clock`。当前时间源采用东京时间（JST）。模型决定外观和排版，来宾负责按秒更新，走时无需反复请求模型。

在调试串口用 `ai status` 查看上一题。新建成功时应有 `last_commits=1`、`presentation=shown` 和 `evidence=verified`。重复同一问题时，模型会根据当前白板重新判断是否需要操作。用 `ai canvas inspect` 对照 `scene_rev` 和 `display_revision`。再问一题或关闭云端会更新或清除这些诊断。

| 观察 | 判断 |
| --- | --- |
| `last_refusal=missing_live_time` 或 `missing_hands` | 某次试绘缺少有效的实时输出。对照最后一次提交和显示结果，确认同轮改稿是否成功。 |
| `last_issue=args_json`、`resumed=1` | 某次模型调用的参数格式不合法。检查 `last_applies`、`last_commits` 和 `presentation`，区分恢复成功与未提交。 |
| `last_commits=1`、`presentation=shown`、`local_receipt=1` | 画面已显示，模型收尾未完成。保留原成果，系统不会重放提交。 |
| `last_commits=0`、`presentation=not_submitted`、`text_recovery=shown` | 新卡片未提交，云端以纯文字提供正文。查看 `evidence` 区分尺寸、空间、格式或未发出操作。 |
| `text_recovery=failed` | 无工具收尾也未返回可验证格式。保留画布和失败状态，禁止自动重放写入。 |
| `preflights=2`、`first_apply=committed`、`blocked_applies=0` | 模型在写入前试排两次，首次正式提交通过。 |
| `first_apply=rejected`、`feedback_rounds=2`、`last_commits=1` | 系统两次把可修正的错误反馈给模型，改稿后成功提交。 |

画布改稿在本题后台完成，首次尝试后最多再改三次。每次均依据原有授权和当前白板重新核对。只读试排不占用正式提交次数。已提交、已取消、权限撤销和需要用户确认的调整不会自动重试。

用 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all --content-only` 验证中文卡片、窄列换行、只读试排、画布未提交时的云端回答与虚假成功拦截。该命令使用独立临时盘和模拟 HTTPS。

只测这两条故障路径可在源码目录运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all --clock-only`。两种架构均使用临时 WA 虚拟机和本机模拟 HTTPS 服务。测试会核对未发布的占位内容、参数格式恢复、时钟区域连续走时、Orbit 外框与导航次数。完整的 `context_test.py all` 也包含这组检查。

### 给本机分配虚拟核心和内存

Windows 项目启动器读取 `out/cross/state/resources.ini`。两个架构共用这份本机设置，基础版和 Orbit 分开配置。以下设置已在本机 64 GiB 内存的开发环境测试。

```ini
[base]
cpus = 4
memory_mib = 4096

[orbit]
cpus = 6
memory_mib = 8192
```

每台虚拟机独立分配资源，内存单位为 MiB。双击 `AIOS.cmd` 时按实际选择的镜像读取配置。手动浏览和带 DeepSeek 的 WA 都使用 `[orbit]`。启动窗口会显示实际请求的 vCPU 和内存。修改后正常关机再打开即可，分辨率和对象盘保持原样。

配置文件留在本机，不随 Git 和发行包复制。移走该文件可恢复默认分配，基础版为 2 vCPU、1024 MiB，Orbit 为 2 vCPU、3072 MiB。自动验收继续使用这组默认值。QEMU 的 `-smp` 和 `-m` 分别指定虚拟处理器数和来宾内存。可用 QMP 的 `query-cpus-fast` 与 `query-memory-size-summary` 核对分配量。Linux 在 `/sys/devices/system/cpu/online` 列出在线 CPU，`/proc/meminfo` 的 MemTotal 扣除了部分保留内存。

### 设置分辨率

双击仓库根目录的 **AIOS-Display.cmd**，输入预设编号或自定义尺寸，例如 `1920x1080`。输入 0 恢复 1280×800，直接回车取消。保存后正常关机，再双击 **AIOS.cmd**。设置只在启动时读取，无需重编译。拖动 QEMU 窗口只调整宿主显示比例。

| 操作 | PowerShell 命令 |
| --- | --- |
| 查看默认尺寸与文件位置 | `.\AIOS.cmd resolution` |
| 为两种架构保存 1080p | `.\AIOS.cmd resolution 1920x1080` |
| ARM64 仅本次使用 2560×1440 | `.\AIOS.cmd run aarch64 --resolution 2560x1440` |
| 调试 4∶3 屏幕上的画布 | `.\AIOS.cmd debug x86_64 aios-protocol --resolution 1024x768` |
| 用临时盘验证指定尺寸 | `.\AIOS.cmd test all --resolution 1920x1080` |
| 清除本机设置 | `.\AIOS.cmd resolution reset` |

宽度范围为 800 到 3840 像素，高度为 600 到 2160 像素。图形启动和交互调试优先使用命令行参数，其次读取本机的 `out/cross/state/resolution.txt`，最后用 1280×800。串口模式忽略已保存的值。自动测试默认使用 1280×800，发行验证始终使用相同的基准。设置与两个对象盘分开存放，不随 Git 或 ZIP 分发。

启动器用同一组宽高设置 VirtIO GPU 的 `xres`、`yres` 和 Linux 的 `video=宽x高-32`。来宾在 `src/display.cpp` 打开 `/dev/fb0`，用 `ioctl(FBIOGET_VSCREENINFO)` 获取实际像素尺寸。Canvas Protocol 在 `src/protocol_ui.cpp` 按宽度除以 160 和高度除以 100 的较小值换算 VU，长边扩展至整个显示面，最后一个单元对齐像素边界。1920×1080 是 178×100 VU，去掉 6 VU 顶栏后可用 178×94。QEMU 宿主窗口缩放可能产生窗口外侧黑边，白板只使用来宾帧缓冲区内的像素。核对串口中的 `Protocol ready` 尺寸和 `build/logs` 中的截图。测试根据相同的换算点击输入球，并在光标之外检查输入框的出现与收起。

### 鼠标跟手与点击定位

Windows 上的 Canvas 0.2 和协议工作台由 QEMU 的 GTK 窗口显示系统指针。已打开的旧版要先正常关机，再双击 **AIOS.cmd**。保留原分辨率和 Windows 显示缩放。可先把指针移到底部输入球，看到“提问”后单击，再用 Esc 收起。右上角的问号可检查另一端的定位。

图形启动器同时设置 `show-cursor=on` 和 `aios.host_cursor=1`。QEMU 把窗口内位置换成 VirtIO Tablet 绝对坐标，来宾 `src/display.cpp` 按 evdev 的轴范围换算到真实帧尺寸。Canvas 不再绘制第二个箭头。单次读取里相邻的移动报告可以合并，按下、释放、滚轮和键盘事件各自保留。空闲移动只在进入或离开控件时触发重绘，拖动预览、计时器和串口更新仍独立处理。

若远程桌面看不到系统指针，可用 `.\AIOS.cmd run --guest-cursor` 临时恢复来宾绘制，也可在解压包使用 `python3 vm.py --guest-cursor`。旧版照片画布、Mac UTM 和非 Windows 后端维持原路径。更新源码后要同步构建来宾再运行，避免新版启动器配旧镜像时出现两个箭头。

### 一键连接 DeepSeek Flash

1. 正常关机，备好在 [DeepSeek 开放平台](https://platform.deepseek.com/api_keys) 创建的 API Key。双击项目根目录的 **AIOS-DeepSeek.cmd**。
2. 在 Windows 黑色窗口的隐藏输入提示处粘贴密钥，按回车。输入时不显示字符，直接回车取消。不要把密钥写在命令行、源码、提问框或聊天中。
3. 首次配置会访问官方 [GET /models](https://api-docs.deepseek.com/zh-cn/api/list-models/) 核对密钥和模型列表。仅验证通过才更新本机设置。等启动器报告云端已开启，再点击底部输入球提问。
4. 此后双击 **AIOS.cmd** 即可启动并启用云端。启动不自动提问。主动提问时会向 DeepSeek 发送问题、近期对话、[白板窗口清单](#拖动后核对白板上的窗口)和获准的工具结果，按[官方价格](https://api-docs.deepseek.com/zh-cn/quick_start/pricing/)计费。已启用表示来宾接受了密钥。余额和实际调用结果需另行核对。若密钥已被撤销，需要更换。

| 操作 | PowerShell 命令 |
| --- | --- |
| 一键启动 x86-64 | `.\AIOS-DeepSeek.cmd` |
| 一键启动 ARM64 | `.\AIOS.cmd run aarch64 --deepseek` |
| 查看本机是否保存过设置 | `.\AIOS.cmd deepseek status` |
| 更换密钥，下次启动生效 | `.\AIOS.cmd deepseek set` |
| 清除保存的密钥，恢复默认离线 | `.\AIOS.cmd deepseek forget` |
| 本次离线，保留设置 | `.\AIOS.cmd run` |

默认使用官方 `https://api.deepseek.com` 和 [`deepseek-flash`](https://api-docs.deepseek.com/zh-cn/)。首次设置后，Windows [DPAPI](https://learn.microsoft.com/en-us/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) 将密钥加密存入 `%LOCALAPPDATA%\AIOS\DeepSeek\` 下按项目路径区分的文件。当前 Windows 账户的进程可使用该凭据，请只在可信的项目和镜像上启用。移动项目或改用其他 Windows 账户需要重新配置。删除本机设置不会终止运行中的会话，另请在来宾串口执行 `ai off` 或正常关机。若密钥泄露，请在开放平台撤销。

启动器为新 QEMU 子进程创建专用管道，第一串口仍在虚拟机窗口中。Linux 6.18 的 `drivers/char/virtio_console.c` 注册命名端口，`src/key_port.hpp` 在降权前从 `/sys/class/virtio-ports` 找到唯一的 `org.aios.deepseek` 并打开对应设备。来宾拿到网络地址、确认模型和服务地址后发出就绪信号。启动器只在收到正确的信号后解密并发送一次。来宾确认后关闭该端口，超时或拒绝也不会重发。普通联网、离线、调试和 Mac UTM 仍按各自原有流程启动。

### 离线操作和可选联网

未连接模型时，图形输入区会保留草稿并提示连接模型。串口 `ask` 也只返回连接提示。离线仍可直接操作窗口和已有控件。使用 `--terminal` 时，输入 `status` 核对架构和对象盘，`ai status` 核对网络、云端开关和密钥状态。离线模式禁止载入模型密钥。

选择 `--network --terminal` 会提供虚拟网卡和 NAT，不映射入站端口。等待 `net=ready` 后，若要自己使用云端，可按原 Shell 流程使用 `ai key` 隐藏输入和 `ai on`。请先核对服务端点，真实提问可能计费。结束后使用 `ai off` 并核对 `key=missing`。Windows 启动器不读取 Mac 的剪辑文件。

### 只拿到 ZIP 时

Windows 解压包使用 `py vm.py --deepseek` 启动并沿用这个目录的配置。更换或清除分别用 `py vm.py deepseek set` 和 `py vm.py deepseek forget`。执行 `py vm.py` 时，基础包离线，文件名带 `-orbit-qemu.zip` 的包进入手动公网浏览。Orbit 包用 `py vm.py --orbit C` 启动离线受控站点。ZIP 不包含用户设置和密钥。

将一个压缩包解压到独立可写目录，安装对应的 QEMU system emulator 和 Python 3.10 以上版本。把 qemu-system-x86_64 或 qemu-system-aarch64 放入 PATH。Orbit 使用支持 virtio-sound-pci 的 QEMU，Windows 已验证 11.2.0。入口根据 arch.txt 选择机器，Windows x86-64 优先 WHPX，其他目标使用 TCG。Mac 日常的 UTM 包与对象盘保持原样。两类包都由 QEMU 直接加载内核和 initramfs。Orbit 包另含 web.img 和 packages.lock。实体机安装程序和板级固件另行开发。

在解压目录运行 `python3 vm.py resolution choose` 打开菜单，或用 `python3 vm.py resolution 1920x1080` 保存到本包的 `state/resolution.txt`。用 `python3 vm.py --resolution 1600x900` 单次覆盖，`python3 vm.py resolution reset` 恢复默认。各解压目录与 Mac 日常 UTM 互相独立。

## 从 Windows 到第一个显示帧

1. tools/cross/setup.py 按 SHA-256 锁定原生工具和目标包。Zig 0.14.1 提供 Clang、LLD、musl 与 libc++。tools/cross/compile_guest.py 从同一组 C++17 源文件生成 x86_64-linux-musl 和 aarch64-linux-musl 静态 ELF，校验机器号 62 和 183。curl 8.23.0 源码通过 CMake 和 Ninja 交叉编译，只启用 HTTP、HTTPS 两类传输，保留 OpenSSL 和 zlib。默认启动不创建虚拟网卡。
2. Windows 使用 Alpine 3.23 的 linux-virt 6.18.69-0-virt 预编译内核和配套模块、BusyBox 1.37.0 静态版。Mac 原有的 Buildroot 2026.02.3、Linux 6.18.7-aios 自编内核和 UTM 日常机独立保留。Windows 这一条路径交叉编译 AIOS 用户态，内核和 BusyBox 按架构取用。软件包版本、摘要见 tools/cross/packages.json，来源为 https://dl-cdn.alpinelinux.org/alpine/v3.23/main/ 下的架构子目录。Windows 采用 Noto Sans CJK SC 生成相同的字形记录，编码器为 FFmpeg Windows 7.1。字宽和媒体字节可能与 Mac 不同。
3. tools/cross/image.py 按白名单写入 newc。x86-64 选 q35、ttyS0，ARM64 选 virt、PL011 ttyAMA0。内核在 init/main.c 的 kernel_init 调用 run_init_process，运行 /init，挂载 devtmpfs，按 modules.dep 的依赖顺序装载驱动，随后 exec /sbin/init。BusyBox 根据 board/virt/overlay/etc/inittab 启动服务。
4. /etc/aios-data 把 /dev/vda 挂到 /data。Core 在 src/main.cpp 检查挂载点和 PID 1，在 src/server.cpp 接收 Unix socket 请求，核对 SO_PEERCRED 和需要时的 SO_PEERPIDFD。权限分派在 src/core.cpp，修订号和写入由 src/store.cpp 管理。只让独立的初始化来宾格式化临时空白模板。日常启动拒绝覆盖已有盘，缺盘或损坏时不要手工格式化旧盘。
5. src/protocol_main.cpp 打开设备后将身份降至 UID 1000。src/display.cpp 读取 evdev，通过 fbdev 写入 virtio-gpu。Linux 6.18 对应 drivers/input/evdev.c 的 evdev_read、drivers/video/fbdev/core/fb_chrdev.c 的 fb_write 和 drivers/gpu/drm/virtio/。离线启动参数 aios.canvas02=1 选择可组合画布，既不请求 DHCP 也不打开运行密钥串口。启动时查找 CP discover version=0.2、CP frame written、Protocol ready 1280x800 和 core=1。

## 在两台电脑之间协作

- 源码以 Git 为准。先在开发分支上通过测试，提交并推到私有仓库。另一端先 fetch，再检出该分支或快进到已评审的提交。只切换干净工作区，不复制 .git、.cache、out、build、.utm、objects.img 或凭据。Windows 检出采用 LF，保留 Mac 端脚本的可执行标记。新增脚本在 Windows 上提交时需检查 Git 索引中的执行位。
- x86_64 和 aarch64 的持久盘分别放在 `out/cross/state/<架构>/objects.img`。构建时将完整镜像按摘要放入 `out/cross/images/<架构>/`，再更新 current.txt。旧窗口仍使用启动时的镜像，正常关机后重新打开即可切换。磁盘格式变化时先做离线备份。测试和 GDB 一律只用临时盘。
- Windows 适合定位 C++、IPC、权限、持久化、布局和模拟设备行为。Mac 继续用原来的 ./ai.command 验证日常 UTM、Orbit 外置控件、WPE、音视频和经授权的真实推理。日常机正常关机之后才可按原项目约定运行 make utm。不要把交叉编译包覆盖进现有 UTM。
- 回归记录写明 Git 版本、CPU 架构、内核、运行方式、是否联网和实测范围。切换架构后无需改源文件。开发包位于 out/releases，单个包可与同名 .sha256 核对。这些开发包只供内部测试。对外分发的 UEFI 版用独立的[发布流程及对应源码](58-uefi.md)。

## 调试与验收

debug 子命令打开临时来宾并用 QEMU 的 -S 和 -gdb tcp:127.0.0.1:1234 暂停启动。多架构 GDB 18.1 加载 build/cross/<架构>/ 中的带符号 ELF，设置硬件断点 hbreak main。一次只调一台。输入 bt 看调用栈、list 看代码、next 单步、continue 继续、quit 结束。编译为 -O2，部分变量可能被优化。系统调试器共用整个虚拟 CPU 的地址空间，定位时还需核对进程和调用栈。当前未提供与预编内核匹配的 vmlinux 源级调试包。

临时盘测试从串口确认版本、架构、Core 和 Shell 的不同 PID、UID 1000、存储状态及 admin 拒绝。然后写入一条对象，通过 QMP 注入指针和 Esc，比对真实帧缓冲变化。关机后重新启动同一临时盘，读回修订号 1，再按 D 展开协议工作台的明细。日志和抓帧位于 build/logs。Windows 模拟 16550 的短时间突发输入可能丢字节，自动测试逐字节发送。排障时先看串口的最后一条响应。

基础版网络测试单独启动临时来宾，从 QEMU 内置 DHCP 获取地址，核对网卡就绪且未配置模型密钥。它不会向模型或网站发请求。Orbit 联网测试单独执行。Mac 完整回归、UTM 图形验收、模型调用及实体设备适配需要单独记录。

在 Windows 运行 `.\.cache\win\python\python.exe -B -X utf8 -m unittest discover -s tools/cross` 检查启动选项、DPAPI 和模拟的账户验证。再运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/test_deepseek_vm.py`，两套 QEMU 分别用临时盘和随机测试密钥，检查网络就绪、模型、云端开关和 `ai off` 后的状态。测试不会访问已保存的用户密钥或向模型提问。
