# 33 · 在 Windows 上交叉编译和调试两套 AIOS 虚拟机

## 打开虚拟机

已搭建的电脑双击仓库根目录的 **AIOS.cmd**。默认打开 x86-64 的原生 Canvas 0.2。留白是首屏设计，按 H 看帮助，点击底部小球或按 / 展开输入，Esc 收起。未配置一键连接时默认离线。需要体验可以直接操作的图解时，选下方的 protocol 工作台，用 D 展开明细、方向键调整等待时间、A 设置闹钟。关机请点右上角电源并确认，等 QEMU 退出再启动同一架构。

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
| 自动核验两个架构的调试器 | `.\AIOS.cmd check-debug all` |
| 依次构建、测试、打包 | `.\AIOS.cmd release all` |

### 在 Windows 使用 Orbit

**直接浏览网页**。双击根目录的 **AIOS-Orbit.cmd**（x86-64）或 **AIOS-Orbit-ARM64.cmd**（ARM64）。等 Orbit 起始页出现，按 **Ctrl+L** 输入 `www.kernel.org` 并回车。也可输入搜索词。F2 收起，F1 恢复。确认关闭后再按 F1 会打开一个没有历史的新会话。浏览器保留单标签、用户手势下的同窗跳转、中文字体和媒体播放。网页只接受公共域名的 HTTPS 443。手动浏览不需要模型或密钥。

**让 AI 打开网页**。已完成一键配置并构建 Orbit 时，双击 **AIOS.cmd** 或 **AIOS-DeepSeek.cmd** 使用与 Mac 日常机对应的 WA。等云端启用，按 / 后输入 `open www.kernel.org in orbit` 并回车。AI 入口先显示画布，收到请求后才会布置控件和导航。用户主动提问可能计费。未配置云端时 **AIOS.cmd** 继续启动基础离线画布。显式 `.\AIOS.cmd run --base --deepseek` 可继续在原基础盘上使用云端。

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
| 额外检查 WebM 的 VP9 和 Opus | `.\.cache\win\python\python.exe -B -X utf8 tools/cross/orbit_media_test.py all --webm --audio` |
| 主动联网，测试真实 HTTPS 和 WA/WB 启动边界 | `.\AIOS.cmd orbit-test-web all` |
| 构建、离线交互、媒体验收和生成两个 Orbit ZIP | `.\AIOS.cmd orbit-release all` |

以上命令中的 `all` 可换为 `x86_64` 或 `aarch64`。新电脑先运行 `.\AIOS.cmd setup`。基础版与 Orbit 各有独立的构建和发布入口。先执行 `build all` 可同时保留显式离线入口。日常启动读取当前镜像，更新时待旧窗口正常关机再重开。Orbit 使用 `out/cross/state/<架构>/orbit/<模式>/objects.img`，外置控件用 `WA-scene`。初次进入新模式会看到空的对象盘，原盘仍在 `out/cross/state/<架构>/objects.img`，用 `.\AIOS.cmd run` 返回。两台电脑不交换对象盘、浏览数据或密钥。

W 和 C 都由独立 Orbit 客户端提供手动界面。WA、WB 和对应的本地模式 A、B 通过 Canvas 接入，A 可选择导航栏方位、控件和顺序，B 选预绑定变体。仅 WA 可加 `--scene` 做单页外置控件实验。C、A、B 的浏览服务只能访问隔离的来宾测试站。W、WA、WB 通过来宾代理访问公网。使用 `--terminal` 时输入 `ai orbit status` 查看服务状态，自动密钥通道与调试或终端参数互斥。

外置控件实验 `--scene` 默认使用 Mac 验收分辨率 1280×800。可单独指定 `--resolution`，最小窗口 72×48 VU 的内容需放入 1280×800 的共享表面。常规模式继续沿用已保存的分辨率。

### Orbit 构建与验证

1. 项目便携 Python 读取 `tools/cross/orbit-amd64.lock` 和 `orbit-arm64.lock`。软件包来自 Debian 官方 HTTPS 索引，按固定 SHA-256 校验。两个架构共用缓存，锁定 WPE WebKit 2.54.5-1。首轮核对了索引摘要，未独立验证 OpenPGP 签名。若 Debian 滚动仓库已移除某一版本，恢复与锁中摘要一致的归档或重新审核依赖。禁止跳过校验。
2. `orbit_compile.py` 用 Zig 和 musl 构建静态 Core、画布、Orbit、启动器、测试站和代理。`orbit_root.py` 提取开发头文件与库，`orbit_web.py` 编译 glibc 版 `web-runtime`，检查 ELF 目标及加载器。Windows 和 Mac 共用 `orbit/` 中的浏览、输入、布局、授权和 WebKit 源码。
3. `orbit_disk.py` 在临时 QEMU 中格式化新建的 1 GiB 空白文件，由相应架构来宾解包、创建 Linux 链接并生成 GLib schema 缓存。只读卷含 GStreamer 核心插件和 34 个媒体插件。启动时对象盘为 vda，只读 ORBITWEB 为 vdb。使用 2 个虚拟 CPU、3 GiB 来宾内存及 VirtIO Sound 单路播放。WebKit 运行在独立的用户、网络和挂载环境中，只暴露播放设备。未配置麦克风和摄像头。
4. 离线回归在临时对象盘启动同一套程序，用 QMP 操作指针键盘并核对帧缓冲、沙箱和退出状态。媒体测试只在临时 initramfs 加入测试站。公网测试在内存中比较网页像素。另用 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/test_deepseek_vm.py --orbit WA` 验证随机值握手、无自动导航和清除。真实模型、实际扬声器听感和 Mac UTM 分开验收。

排查时先查 `build/cross/<架构>/orbit/web-assemble.log`，再看 `build/logs/orbit-<架构>-C/orbit-serial.log`。Linux 6.18 的 `fs/namespace.c` 处理 mount，`kernel/nsproxy.c` 中的 unshare_nsproxy_namespaces 建立独立命名空间，`sound/virtio/virtio_card.c` 中的 virtsnd_probe 注册声卡。来宾 `orbit/launch.cpp` 挂载浏览卷并降权，`orbit/engine.cpp` 接收共享内存帧，再由 `orbit/host.cpp` 合成。先看 `Orbit WPE started`，点击后确认 `document` 前进并核对实际画面。第一帧可能仍是白色。遇到播放错误，结合媒体测试中的真实帧变化、暂停、恢复及 guest-output.wav 检查。

Windows Orbit 将已启用的 VirtIO 磁盘、随机数、音频、网络和密钥串口设备设置为 `ioeventfd=off`，以降低 QEMU 在快速关机时遇到无效句柄的风险。定位异常时同时核对 `Requesting system poweroff`、`reboot: Power down` 和 QEMU 退出码。若反复遇到错误，先用临时盘复测，不要格式化原盘。

### 输入响应和硬件加速

在 Windows x64 主机日常运行 x86-64 来宾时，启动器用 `q35,accel=whpx:tcg` 优先尝试 Windows Hypervisor Platform。初始化失败时 QEMU 可在同一次启动内改用 TCG。ARM64 来宾、GDB 调试及常规自动回归沿用 TCG。启动器无需更改 Windows 功能、BIOS 或引导配置。要用软件模拟对照，执行 `.\AIOS.cmd run --orbit W --tcg`。若窗口已打开，请在 AIOS 右上角正常关机再重新启动。

输入经过 Linux 6.18 的 `drivers/input/evdev.c`、`evdev_read`、`src/display.cpp` 和 `src/protocol_main.cpp`。按键到达时 poll 即可返回。旧路径会为按键松开和仍未更新的浏览表面绘制整帧。1920×1080 下单次写入约 7.91 MiB。新路径按顺序处理同一次 evdev 读取中的连续草稿编辑，一次绘制结果。遇到回车、Esc、修饰键和指针事件会结束合并。网页仍收到按下、释放和移动事件。WebKit 或控件发生可见变化后再合成。原有帧写入成功后才更新命中区域的规则不变。

在项目根目录运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/input_latency.py x86_64`，加 `--tcg` 用软件模拟对照，换 `aarch64` 检查 ARM64。测试使用本机分配量、临时盘和离线 A/C 模式，读取 QMP 的实际加速器并在内存中比较 1080p 输入区像素。快速输入的 11 个字符间隔约 12 ms，计时包含发送和抓取画面的时间。结果不含物理键盘、GTK 窗口或显示器的延迟，也不含模型回复时间。

### 拖动后核对白板上的窗口

原生窗口也能按显示名称查询。例如白板上有 Clock 和 Memos 时，先拖 Memos 再拖 Clock，点输入球，输入 `Where is Memos?` 或 `Do you see a memos widget on the whiteboard?`。查询全部对象可输入 `What's on the whiteboard?`。支持中英文常见位置和可见性问法，英文名称不区分大小写。查询不改变当前选中对象，同名时列出多个位置。没有可用标题的对象仍以类型显示。

合成器只为成功写出的帧记录标题来源。原生标题、标签及独立的短静态文字可用于本机匹配，不读取隐藏控件、动态值或预制件内部。匹配不授予编辑权限。更复杂的云端对话仍沿用上下文共享设置，已获准的相关视图用本题的提及顺序标记，系统不会为此把卡片文字追加到模型请求。用户自行输入的问题仍按原规则处理。

要移除白板上标题为 MEMO 的原生窗口，直接输入 `remove memo` 或 `移除 MEMO`。用其他窗口的完整标题也可以。无需开启 K 或连接云端。已固定的窗口请先取消固定。找不到唯一目标时保留原状。只移除当前窗口，未保存的窗口内容会随之消失，已保存的对象不受影响。浏览器仍由自己的控件管理。

在 Orbit 标题栏拖动，松开后点击底部输入球，输入 `Where is Orbit?`。也可以在调试串口输入 `ask 浏览器还在白板上吗？` 或 `ask 白板上有什么？`。这些简单查询直接读本机最近成功显示的外框。坐标原点在白板左上角，单位是 VU。按 F2 收起，再问位置会得到恢复提示，按 F1 恢复后能查到原位置。确认关闭会结束自主浏览会话。

一般问答沿用上下文权限。希望 DeepSeek 结合当前白板布局回答时，在顶栏点「上下文 K」，核对接收方后选「仅下一题」，再提问。单题授权也会被本地问题消耗。A/B 和 WA/WB 的普通画布请求只有通过 Core 发现检查才能获得 Orbit 的只读外框和显示状态。C/W 保留本机查询。不会因此发送网址、页面内容、地址栏草稿或截图。

调试可对照 `ai orbit status` 的 `window`、`bounds` 与 `ai canvas inspect` 的 `browser`。拖动预览或写帧失败时状态为 `pending`，不提供旧坐标。外框可见与网页已加载分别检查。普通画布窗口拖离旧命中区后，用 `ai context status` 看 `selected`，用 `ai layout list` 核对位置和 `manual` 保护。

运行 `.\AIOS.cmd orbit-test all` 验证移动、收起、恢复、关闭和重开。离线用例还会在 Orbit 旁放置带时间字段的 MEMO 与短文字 Clock，先拖 MEMO 再拖 Clock，核对名称、坐标、正文过滤、重复移除和零模型请求。在 1920×1080 下运行上一节的 `input_latency.py`，还会把 Orbit 从 (2, 12) 拖到 (29, 18)。每 VU 为 10.8 像素，两个边界分别取整会让相同的 117 × 72 VU 外框改变一个像素。松手后 `Host::configure` 会同步实际内容尺寸，测试再确认地址栏仍能接收输入。

在源码仓库运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/context_test.py all`，用临时 WA 来宾对照本机 HTTPS 服务收到的每条请求。测试要求本机有 OpenSSL 命令，使用临时测试证书、随机测试值和合成窗口。检查首问与工具后续请求各有一份最新摘要，核对拖动后坐标和只读状态、单题到期、撤销及本机移除。测试不调用真实模型。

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

启动器用同一组宽高设置 VirtIO GPU 的 `xres`、`yres` 和 Linux 的 `video=宽x高-32`。来宾在 `src/display.cpp` 打开 `/dev/fb0`，用 `ioctl(FBIOGET_VSCREENINFO)` 获取实际像素尺寸。Canvas Protocol 在 `src/protocol_ui.cpp` 按宽度除以 160 和高度除以 100 的较小值换算 VU，等比居中。宽高比与 16∶10 不同会有边距。核对串口中的 `Protocol ready` 尺寸和 `build/logs` 中的截图。测试根据相同的换算点击输入球，并在光标之外检查输入框的出现与收起。

### 鼠标跟手与点击定位

Windows 上的 Canvas 0.2 和协议工作台由 QEMU 的 GTK 窗口显示系统指针。已打开的旧版要先正常关机，再双击 **AIOS.cmd**。保留原分辨率和 Windows 显示缩放。可先把指针移到底部输入球，看到“提问”后单击，再用 Esc 收起。右上角的问号可检查另一端的定位。

图形启动器同时设置 `show-cursor=on` 和 `aios.host_cursor=1`。QEMU 把窗口内位置换成 VirtIO Tablet 绝对坐标，来宾 `src/display.cpp` 按 evdev 的轴范围换算到真实帧尺寸。Canvas 不再绘制第二个箭头。单次读取里相邻的移动报告可以合并，按下、释放、滚轮和键盘事件各自保留。空闲移动只在进入或离开控件时触发重绘，拖动预览、计时器和串口更新仍独立处理。

若远程桌面看不到系统指针，可用 `.\AIOS.cmd run --guest-cursor` 临时恢复来宾绘制，也可在解压包使用 `python3 vm.py --guest-cursor`。旧版照片画布、Mac UTM 和非 Windows 后端维持原路径。更新源码后要同步构建来宾再运行，避免新版启动器配旧镜像时出现两个箭头。

### 一键连接 DeepSeek Flash

1. 正常关机，备好在 [DeepSeek 开放平台](https://platform.deepseek.com/api_keys) 创建的 API Key。双击项目根目录的 **AIOS-DeepSeek.cmd**。
2. 在 Windows 黑色窗口的隐藏输入提示处粘贴密钥，按回车。输入时不显示字符，直接回车取消。不要把密钥写在命令行、源码、提问框或聊天中。
3. 首次配置会访问官方 [GET /models](https://api-docs.deepseek.com/zh-cn/api/list-models/) 核对密钥和模型列表。仅验证通过才更新本机设置。等启动器报告云端已开启，再点击底部输入球提问。
4. 此后双击 **AIOS.cmd** 即可启动并启用云端。启动不自动发送问题。主动提问会向 DeepSeek 发送问题、近期对话和获准的工具结果，按[官方价格](https://api-docs.deepseek.com/zh-cn/quick_start/pricing/)计费。已启用表示来宾接受了密钥，不代表账户余额充足。若密钥已被撤销，需要更换。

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

按 / 后键入 `show me the time` 并回车，可以看到原生东京时钟。它由项目已有的离线规则触发。使用 `--terminal` 时也可在串口发送 `ask show me the time`。输入 `status` 核对架构和对象盘，`ai status` 核对网络、云端开关和密钥状态。离线模式禁止载入模型密钥。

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
- 回归记录写明 Git 版本、CPU 架构、内核、运行方式、是否联网和实测范围。切换架构后无需改源文件。开发包位于 out/releases，单个包可与同名 .sha256 核对。对外分发前还需整理内核、BusyBox 及依赖对应源码和许可材料，项目未执行公开发布。

## 调试与验收

debug 子命令打开临时来宾并用 QEMU 的 -S 和 -gdb tcp:127.0.0.1:1234 暂停启动。多架构 GDB 18.1 加载 build/cross/<架构>/ 中的带符号 ELF，设置硬件断点 hbreak main。一次只调一台。输入 bt 看调用栈、list 看代码、next 单步、continue 继续、quit 结束。编译为 -O2，部分变量可能被优化。系统调试器共用整个虚拟 CPU 的地址空间，定位时还需核对进程和调用栈。当前未提供与预编内核匹配的 vmlinux 源级调试包。

临时盘测试从串口确认版本、架构、Core 和 Shell 的不同 PID、UID 1000、存储状态及 admin 拒绝。然后写入一条对象，通过 QMP 注入指针和 Esc，比对真实帧缓冲变化。关机后重新启动同一临时盘，读回修订号 1，再按 D 展开协议工作台的明细。日志和抓帧位于 build/logs。Windows 模拟 16550 的短时间突发输入可能丢字节，自动测试逐字节发送。排障时先看串口的最后一条响应。

基础版网络测试单独启动临时来宾，从 QEMU 内置 DHCP 获取地址，核对网卡就绪且未配置模型密钥。它不会向模型或网站发请求。Orbit 联网测试单独执行。Mac 完整回归、UTM 图形验收、模型调用及实体设备适配需要单独记录。

在 Windows 运行 `.\.cache\win\python\python.exe -B -X utf8 -m unittest discover -s tools/cross` 检查启动选项、DPAPI 和模拟的账户验证。再运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/test_deepseek_vm.py`，两套 QEMU 分别用临时盘和随机测试密钥，检查网络就绪、模型、云端开关和 `ai off` 后的状态。测试不会访问已保存的用户密钥或向模型提问。
