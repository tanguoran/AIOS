# 50　底部程序坞、窗口管理与 Linux 微信

2026-12-27。Windows 原生 QEMU 内的 AIOS 已在 **x86-64 和 ARM64** 上运行[官方 Linux 微信](https://linux.weixin.qq.com/) 4.1.13.29。两个版本都通过原生 Wayland 显示。程序坞、窗口栈和键鼠路由由 AIOS 提供，微信使用自己的界面和进程。**本篇记录离线机，验证止于登录前。** 微信与 Orbit 同时联网、微信资料盘和高频拖动见[学习记录 51](51-linux-online.md)。

![x86-64 来宾同屏运行 Orbit、测试 WebView 和 Linux 微信](evidence/50-wechat-mixed.png)

图中右侧是用来宾鼠标从微信打开的网络代理设置。测试没有填写代理或登录信息。左侧浏览器停在本机页面，前方的复选框来自合成的 WebView 测试卡片。底部是展开的程序坞。

## 在本机试用

1. 已构建的电脑上双击根目录的 [AIOS-Linux.cmd](../../AIOS-Linux.cmd) 或 [AIOS-Linux-ARM64.cmd](../../AIOS-Linux-ARM64.cmd)。日常 `AIOS.cmd` 入口保持独立。
2. 按 **F7**，或点输入球左侧的四格按钮。点绿色微信图标。初始固定顺序下也可以依次按 **F7、←、Enter**。启动中重复点击合并。四格再点一次可找到 GTK 示例。
3. 用微信自己的控件进入网络代理设置，拖动 AIOS 标题栏，试一下最小化和恢复。微信登录窗声明固定尺寸。要试缩放或最大化，请打开 GTK 示例，拖右下角或点方框。
4. 点输入球右侧的紫色窗口总览，可在应用和卡片之间切换。右键应用图标可选窗口、调整固定项、最小化或请求关闭。Esc 逐级返回。关机使用顶栏电源按钮。

在新电脑上先按 [Windows 构建说明](33-windows-cross.md)准备环境。`linux-build` 包含对应架构的 Orbit 构建。命令行也能只构建一种架构和指定一次性分辨率。

```powershell
.\AIOS.cmd linux-build all
.\AIOS.cmd run-linux x86_64 --resolution 1920x1080
.\AIOS.cmd run-linux aarch64 --resolution 2560x1440
```

双击入口复用本机配置的分辨率、CPU 和内存。每个架构使用独立的 `out/cross/state/linux-<arch>.img` 存储 AIOS 的卡片和偏好。微信和 GTK 的主目录在各自的内存文件系统中，关机清空。开机只准备兼容服务，固定到程序坞不会自动启动客户端。实验机不接外网、不读推理凭据、不挂载日常对象盘。

## 从点击到写屏

1. [程序坞](../../src/dock_input.hpp)按当前已显示列表解析点击。[窗口管理器](../../src/window_manager.hpp)使用窗口类型、实例和代次区分视图。由 [Session](../../src/protocol_main.cpp) 决定激活已有窗口，或从[受信目录](../../src/linux_catalog.h)请求启动固定应用。没有命令行输入口。
2. [linux-launch](../../linuxgui/launch.cpp) 在来宾启动时为每个应用准备单独的挂载、进程、网络、IPC、UTS 命名空间和 UID。兼容卷只读，只启用回环网络。降权后的 [aios-wayland](../../linuxgui/bridge.c) 收到请求才通过 `dbus-run-session` 启动对应客户端。
3. 客户端使用标准 Wayland 和 xdg-shell。每个应用有独立的 wlroots 0.20.2 无头合成器，使用 libwayland-server 1.26 和 Pixman 软件合成。顶层窗、弹出菜单和对话框分别建模。应用负责界面、数据、输入处理和退出决定。
4. 兼容进程通过私有 `SOCK_SEQPACKET` 通道发送[定长消息](../../src/linux_wire.h)及密封的 ARGB 内存文件。[L6 适配器](../../src/linux_host.cpp)核验通道、窗口、帧序号、尺寸、长度和只读条件。[白板](../../src/protocol_ui.cpp)合成原生 Canvas、WebView、Orbit、设置和 Linux 窗口，再叠加系统控件。成功写屏后发布命中和帧回执。单窗限制一张在途帧，最小化后暂停取帧。
5. 键盘跟随焦点，指针按已显示的客户区和缓冲区比例反算坐标。外框沿用可用区边界和 3 VU 格点。菜单点击不穿透，透明像素让给下层。关闭只发协议请求。应用撤下窗口时移除视图，进程退出单独记账。

Core 的 `system.desktop` 保存固定顺序和自动收起偏好。Linux 应用不注册 AIOS 业务能力，界面像素、输入和账号信息不会进入模型上下文。可查看[能力全集](../capabilities.md#程序坞和原生-linux-窗口)、[程序坞设计](../dock.md)和[原生兼容边界](../linux-apps.md)。

## 来宾实测

[自动回归](../../tools/cross/dock_test.py)通过 QMP 发送键鼠，读取来宾帧缓冲和串口事件。每次使用临时对象盘，核对 `cloud=off key=missing`、`turns=0`，不发起浏览导航。下面的项目均在本机两种架构通过。

| 场景 | 如何判定 |
| --- | --- |
| 基础版与 Orbit | 打开、折叠、菜单外点击、右键管理、恢复 Orbit。再次启动同一临时盘，核对固定项和自动收起偏好，Orbit 仍是空地址框 |
| 11 个窗口的总览 | [十卡实验](../../tools/cross/cards_test.py)用最大化 Orbit 遮住十张 WebView。按 F7、→、Enter、Page Down、Enter，第二页的目标卡片回到前面。实际可见的颜色标记从 0 变为 1，点 Orbit 标题栏后回到 0。卡片未收到额外点击 |
| 1280 × 800 混合白板 | 微信客户区出现 280 × 380 缓冲。点击进入设置，拖到 `[122,18,36,53]`。总览激活 WebView，菜单外点击没有切换卡片复选框。微信最小化再恢复仍是原设置页，只启动一次 |
| 1920 × 1080 | 10.8 像素/VU。连续两次用键盘激活微信，只创建一个客户端。鼠标打开设置，拖到屏幕外侧时左上角停在 `(0,6)`。程序坞右键请求关闭，核对撤窗与退出码 0 |
| 2560 × 1440 | 未加测试钩子的实验镜像。微信提交 560 × 760 双倍密度缓冲。实际点击、最小化、还原、关闭后重开。新窗口有新 ID，第二次关闭仍正常退出 |
| 停顿及恢复 | 仅测试兼容进程[暂停 GTK 客户端](../../tools/test-linux-stall.h)并核对进程已停止。恢复前能调出微信、点击进入设置和打开程序坞。恢复后 GTK 能接收键盘、选中下拉菜单项、打开字体对话框。F6 仍可切换系统设置，窗口可调整大小、最大化、还原、关闭 |
| 原生客户端断连 | 只在测试机断开第一个 GTK 客户端的 Wayland 连接。观察窗口 1 撤下、退出码 1，微信仍然显示原设置页。通过程序坞重开 GTK，核对窗口 2 正常关闭、退出码 0，微信进程只有一个。该测试覆盖客户端断连，桌面合成服务自身崩溃的恢复仍待实现 |
| X11 探针 | 另一个临时镜像只用 Xwayland 运行 `xeyes`，检查黑白像素和撤窗。微信和常规 GTK 示例都走 Wayland |

GTK 完成字体测量前后的外框宽度可能不同。实测有先报 150 VU 再扩大到 160 VU 的情况。断连重开测试通过程序坞选中当次窗口，并按编号检查关闭请求和结果。生产用两个架构的兼容进程都按无测试开关配置重新编译，与启动镜像使用的二进制逐字节一致。

2560 × 1440 分辨率下的三轮观测如下。QEMU 使用 TCG，每个来宾分配 6 个 vCPU、8192 MiB。用宿主单调时钟从程序坞点击到第一次收到 `LINUX presented`，包含输入等待与串口观测开销。该时刻代表白板已经写入一帧。客户端初始化和网络就绪另计。表中为中位数，括号内是三轮最小值和最大值。宿主同时运行其他测试，这些数值只适合作本机排查的参考。

| 实验机 | 首次启动微信 | 同一来宾正常退出后再开 |
| --- | ---: | ---: |
| x86-64 | 4.67 秒（4.62–4.72） | 1.47 秒（1.44–1.58） |
| ARM64 | 4.36 秒（4.16–4.47） | 1.53 秒（1.42–1.67） |

[ARM64 双倍密度实测原图](evidence/50-wechat-arm64.png)与 [GTK 多窗口总览实测原图](evidence/50-gtk-windows.png)均由 QEMU 从临时来宾直接导出。常规回归不保留微信画面。

## 复现和排查

```powershell
.\AIOS.cmd build all
.\AIOS.cmd linux-build all
.\AIOS.cmd test-capabilities
.\AIOS.cmd test-shared all
.\AIOS.cmd test-dock all
.\AIOS.cmd test-cards all
.\AIOS.cmd linux-test all
```

与桌面同批运行的检查也已通过。基础版、Orbit 和来宾测试均覆盖两种架构。MCP 与本地服务的云端部分使用模拟服务，按 WA、WB 分别启动临时机。表中的命令从项目根目录运行。

| 覆盖范围 | 复现方式 |
| --- | --- |
| 启动器、分辨率、隔离配置等 42 个 Windows 单元测试 | `.\.cache\win\python\python.exe -B -X utf8 -m unittest discover -s tools/cross` |
| 能力表与 10 个检查器用例，每种架构 18 项共享 C++ 测试 | 上方的 `test-capabilities` 和 `test-shared all` |
| 基础系统与 Orbit A、B、C，输入、离线导航、沙箱和会话 | `.\AIOS.cmd test all`、`.\AIOS.cmd orbit-test all` |
| 白板动效、最大化与弹层 | 分别用 `x86_64` 和 `aarch64` 替换 `<arch>`。运行 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/motion_test.py <arch>` 和 `.\.cache\win\python\python.exe -B -X utf8 tools/cross/workspace_test.py <arch> --mode A --resolution 1920x1080` |
| 桌面恢复、遮挡后编辑、批量关窗、WebView 与业务对象 | `.\AIOS.cmd test-mcp all` |
| 提醒、后台计时、计算器按键、设置主题与重启 | `.\AIOS.cmd test-services all` |

- **构建**　[打包脚本](../../tools/cross/linux_disk.py)按架构校验官方 DEB 的 SHA-256，提取程序和依赖。Debian 依赖见 [amd64 锁文件](../../tools/cross/linux-amd64.lock)与 [arm64 锁文件](../../tools/cross/linux-arm64.lock)。厂商同名文件更新时会拒绝摘要不符的包。请先核对版本和来源再更新锁定值，保留旧版验收记录。应用包和只读卷仅在本地构建，普通镜像与发行包均不携带微信。
- **文件位置**　对应架构的实验启动文件和只读兼容卷位于 `build/cross/<arch>/linux/`，分别名为 `initrd.gz` 和 `linux.img`。本次 x86-64 兼容卷为 1600 MiB，ARM64 为 1536 MiB。体积包含 Linux 用户态、字体、GTK 示例、微信和卷内空闲空间，不能用它估算运行内存。
- **启动**　[实验机入口](../../tools/cross/linux_guest.py)核对 Orbit 构建代次、实验启动文件和只读卷。更新 Orbit 后若报告 `Stale Linux guest`，重新做对应架构的 `linux-build`。若缺少 `LINUX ready`，先看兼容卷、命名空间和降权。只有 `LINUX process` 没有 `LINUX presented`，应从客户端启动、协议映射、首帧和写屏逐层检查。
- **输入或关闭**　按窗口编号比对 `LINUX presented`、`LINUX geometry`、`DOCK action`、`LINUX close`、`LINUX unmapped`、`LINUX exit`。只出现 `requested=1` 说明请求已发送。窗口可能仍在等用户操作或已进入后台。禁止据此补发强制终止。

尚未验证 macOS UTM、真实账号、消息与文件收发、语音视频、中文输入法、系统托盘、跨应用剪贴板、通知和任意第三方安装。独立资料盘与网络已在[联网入口](51-linux-online.md)另行验收。
