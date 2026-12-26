# 42　从 App Surface 到十张可交互的 WebView 卡片

本文保留 P0 的隔离实验。要在日常 Orbit 开发镜像中通过自然语言生成和编辑卡片，请看 [P1 动态卡片](43-ai-web-cards.md)。

这是 [v0.0.7 的 P0](../web-cards.md#交付顺序与验收)。Windows 原生 QEMU 的 x86-64 和 ARM64 来宾使用 Linux 6.18.69、WPE WebKit 2.54.5、1600 × 900、6 vCPU、8 GiB。卡片和 Orbit 在同一块 Living Canvas 上，由 `aios-protocol` 独占显示和物理输入。

![十张不同尺寸的 WebView 在 AIOS 白板上运行，Orbit 收在顶栏](evidence/42-cards.png)

## 试用与复现

在已构建过 Orbit 的 Windows 工作树运行以下命令。首次准备工具和依赖见[双架构构建说明](33-windows-cross.md)，缺少基础产物时先运行 `.\AIOS.cmd orbit-build all`。

| 命令 | 用途 |
| --- | --- |
| `.\AIOS.cmd run-cards` | 打开 x86-64 离线临时机。可加 `aarch64` 指定 ARM64 |
| `.\AIOS.cmd test-cards all` | 依次验证两种架构的传输与合成、十卡交互和关机。也可用 `x86_64` 或 `aarch64` 单测 |
| `.\.cache\win\python\python.exe -B -X utf8 tools/cross/surface_test.py all` | 只跑无盘 Linux 的传输与双表面回归 |

拖动标题可移动卡片。悬停或选中后点 × 可关闭，F3 以新实例重开最近关闭的卡片。Study 和 Signal 支持拖右下角调节尺寸、最大化与还原。F1 展开 Orbit，F2 收起。左上角的小圆点用于读回测试结果，按下方按钮时在红绿之间切换。点击 World time 的小圆点会让该卡脚本忙等 12 秒，此时可继续操作其他卡。退出后临时对象盘随测试目录回收。

## 从提交到点击

1. [启动器](../../orbit/launch.cpp)仅在 `AIOS_CARDS` 测试构建中启动 UID 1004 的离线卡片进程。卡片和 Orbit 复用只读依赖卷，各有独立网络、挂载、IPC 命名空间和临时目录。卡片进程没有显示、输入、磁盘或 Orbit 业务套接字。每个连接校验对端 UID、启动器签发的 PID 记录和存活状态。
2. [窗口管理](../../orbit/cards-host.hpp)按测试描述中的 VU 宽高和 `resizable` 配置每张卡，分开处理外框、内容视口和运行时缩放。每张卡有独立监听端点。一个[离线生产者](../../orbit/cards-runtime.cpp)共享 Headless 显示连接，为每张卡创建独立的 WebView 和临时网络会话。网页无业务命令通道。
3. WPE 通过 `buffer-rendered` 借出 ARGB 帧。生产者按行距校验并复制，透明像素与白底混合成 XRGB。`Client::submit` 写入一块空闲共享缓冲区，用 Unix 域 `SOCK_SEQPACKET` 提交帧号和配置序号。两块都忙时保留最新待交帧。`Server::poll` 复制为合成器私有快照后发 `Release`，此时生产者可以复用该缓冲区。
4. [SurfaceSource](../../src/surface_source.hpp)统一提供配置、快照、帧确认、输入、可见性和关闭接口。[SurfaceGroup](../../src/surface_group.hpp)在一张卡内按绘制顺序合成多个来源。`begin` 限定内容区，`draw` 对目标、外框、屏幕和当前裁剪区求交。仅记录生产者、连接代次、配置、帧号与命中区域。原始指针仅在同步绘制时使用。
5. [Session::paint](../../src/protocol_main.cpp)经 `Display::present` 成功写完所有行且出入场动画结束后，才切换命中表并发送 `Presented`。它证明本地完成写帧。测试另用 QMP 读取虚拟显示像素。传输已释放、系统已写帧、用户屏幕实际呈现是三个不同的观测点。
6. [Display::next](../../src/display.cpp)在同一 `poll` 中监听 evdev、Orbit 和十个卡片端点。鼠标按显示层级逆序命中，按下取得指针捕获，键盘只发给焦点持有者。移出原区域时只能由原目标接收或取消该序列。关闭先清捕获与焦点，再释放监听器和 WebView。重连后即使大小和帧号相同，旧代次也不能获得输入或回执。

在 Linux 6.18.69 中，传输可从 `net/unix/af_unix.c` 的 `unix_seqpacket_sendmsg`、`unix_seqpacket_recvmsg`，以及 `mm/memfd.c` 的 `memfd_create` 跟踪。输入从 `drivers/input/evdev.c` 的 `evdev_read` 进入用户态。显示沿 `drivers/video/fbdev/core/fbmem.c` 的 `fb_write` 进入 DRM fbdev。排查点击先对照来宾串口的 `CARDS_LAYOUT`、`CARDS_POINTER`、`CARDS_MARK`，再看屏幕读回。

## 验收记录与限制

| 检查 | x86-64 | ARM64 |
| --- | --- | --- |
| 单表面和双表面共用合成路径，独立提交、裁剪、透明度、焦点、捕获、写帧失败、尺寸往返与断线重连 | 通过 | 通过 |
| 十张卡同屏，Orbit 连续两次最大化与还原后，逐卡四轮点击 | 40/40 | 40/40 |
| 时钟脚本阻塞 12 秒期间，其他九卡逐卡四轮点击 | 36/36 | 36/36 |
| 固定卡拖动，允许调整的卡片改尺寸、最大化还原，关闭释放后新建 | 通过 | 通过 |
| 键盘仅激活聚焦按钮，跨卡拖动释放不误触 | 通过 | 通过 |

[两种架构的串口采样](evidence/42-cards.txt)列出卡号、按下、松开和色标变化的来宾毫秒时间，以及每个视口的位置和大小。时钟脚本实测阻塞 12000 ms 和 12006 ms。Study 改变卡片状态后，视口由 324 × 324 调到 297 × 297，最大化至 1600 × 819 后还原，状态保持。顶部 6 VU 和标题 3 VU 共占 81 像素。

首轮发现时钟按下与松开之间恰逢定时刷新时，WPE 收到两次鼠标事件，但按钮没有激活。旧页面每秒重新赋值 `btn.textContent`，替换了按钮内的文字节点。用跨一次刷新的长按复现后，将时钟按钮移出刷新函数，秒表只在状态改变时改标签。回归检查按下、松开、色标变化的卡片编号和顺序，每轮核对十张或九张卡的实际像素，不补点。

[传输测试](../../orbit/test-surface.cpp)在 Linux 真实套接字和共享内存上组合两个受控像素来源，另测跨进程唤醒。[十卡测试](../../tools/cross/cards_test.py)加载固定 HTML，经虚拟鼠标和键盘进入来宾，逐次检查状态。原始日志位于 `build/cross/surface-<arch>.log` 和 `build/logs/cards-<arch>/orbit-serial.log`。截图位于同目录 `cards.png`。

本次未启用联网和推理。实验使用编译期的[测试文档](../../orbit/cards-fixtures.hpp)与窗口描述。Orbit 继续使用原生控件，混合 WebView 工具栏、开放脚本、WidgetSDK、模型编辑、Wayland 客户端和 Mac UTM 验收仍待后续工作。十个 WebView 共享卡片宿主，单卡脚本阻塞测试不能证明共享进程故障隔离。[上次实验](41-webviews.md)的性能数字只适用于其直接写屏路径。
