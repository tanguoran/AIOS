# 51　微信联网、独立应用盘与高频拖动

2026-12-27，Windows 原生 QEMU，x86-64 和 ARM64。原来的[离线实验](50-linux-apps.md)保留。两套入口共享只读程序文件，分别使用独立的可写盘。

## 从这里启动

| 架构 | 微信、Orbit 联网，沿用本机 DeepSeek | 离线实验，微信资料关机清空 |
| --- | --- | --- |
| x86-64，Intel / AMD 电脑优先 | [AIOS-Linux-Online.cmd](../../AIOS-Linux-Online.cmd) | [AIOS-Linux.cmd](../../AIOS-Linux.cmd) |
| ARM64 交叉测试 | [AIOS-Linux-Online-ARM64.cmd](../../AIOS-Linux-Online-ARM64.cmd) | [AIOS-Linux-ARM64.cmd](../../AIOS-Linux-ARM64.cmd) |

首次启动联网版先创建微信盘，等桌面出现。按 **F7** 或点输入球左边的四格按钮，再点绿色微信图标。微信只在你点开后连接登录服务。Orbit 开机保留左上角空地址框，输入网址按回车。要展开空白浏览器，按 **F1**。已在此项目配置 DeepSeek 时，启动器会在网络就绪后连接，点击输入球才提交问题。没有配置时，两个应用照常联网。

- 拖微信或展开的 Orbit，按住标题栏。拖小地址栏，按住左边的点状把手。
- WebView 卡片悬停后拖上边中央把手。原生 Canvas 或设置卡片拖标题或非交互空白处。网页、按钮、输入框和滚动条按各自的交互规则处理。
- 通过 **AIOS 顶栏电源**正常关机，等待虚拟机退出。强关 QEMU 会跳过应用退出和卸载步骤。备份独立盘前先关机。

已有构建可直接双击。新电脑按[Windows 开发说明](33-windows-cross.md)准备工具，在项目根目录构建。以下命令可单独使用。分辨率和 `--tcg` 只影响本次启动。

```powershell
.\AIOS.cmd linux-build all
.\AIOS.cmd run-linux x86_64 --online
.\AIOS.cmd run-linux x86_64 --online --no-deepseek
.\AIOS.cmd run-linux x86_64 --online --tcg --resolution 1600x900
.\AIOS.cmd run-linux aarch64 --online
```

## 资料放在哪里

各架构的 `<arch>` 分别为 `x86_64` 和 `aarch64`。下表前三个文件在 `out/cross/state/`。用户目录不打包，不写入 Git。

| 宿主文件 | 归属及保存内容 | 来宾内位置 |
| --- | --- | --- |
| `wechat-<arch>.qcow2` | 微信自己的登录资料、设置、数据库和保存在主目录里的附件。64 GiB 是虚拟容量，文件按需增长，实测新建约 12 MiB | 联网机第四块盘 `/dev/vdd`，只在微信的挂载空间中挂到 `/home`，UID 1010 的 `HOME=/home/app` |
| `linux-online-<arch>.img` | 联网桌面的 AIOS 对象、卡片和偏好 | `/dev/vda`，由 Core 管理 |
| `linux-<arch>.img` | 离线实验桌面的 AIOS 对象、卡片和偏好 | 仅离线机挂载 |
| Orbit 和 Linux 应用只读镜像 | WebKit、wlroots、GTK 和官方微信程序文件 | 第二、三块盘，各自只读。微信进程看不到原始块设备 |

[创建器](../../tools/cross/wechat_profile.py)只在目标文件不存在时启动无网格式化来宾，使用 [qcow2 格式](https://www.qemu.org/docs/master/interop/qcow2.html)。它只看见新建的空盘，准备带日志的 ext4、独立机器标识和应用目录，再发布新文件。已存在的盘只检查格式，异常时停止。来宾再验卷标、目录属主和权限。挂载失败时不会改用空白临时账户。不要通过删盘排障。宿主应留足实际可用空间，盘文件包含个人数据，需要像聊天备份一样保管。

[启动进程](../../linuxgui/launch.cpp)在关机时通过私有通道请求[合成进程](../../linuxgui/bridge.c)关闭顶层窗口，等待客户端退出。系统关机有 3.5 秒的应用退出宽限，之后结束该应用的进程空间。守护进程等待写入者退出，执行 `syncfs` 和卸载，随后 AIOS 对象盘切为只读。普通关窗仍由应用决定是否驻留。虚拟机不会替微信决定何时重新认证。保留文件不能保证服务端持续认可上次登录。

## 网络和凭据

[启动器](../../tools/cross/linux_guest.py)为联网版选择 Orbit WA，主网卡 `eth0` 通过 DHCP 接入 [QEMU 用户网络](https://www.qemu.org/docs/master/system/devices/net.html)。Orbit 继续通过原有代理访问公网 HTTPS。DeepSeek 使用原有的 Windows 用户配置和命名 VirtIO 通道。只有当前启动的来宾报告就绪后才发送一次，凭据不放入镜像、命令行或微信目录。`--no-deepseek` 跳过本次凭据读取。

[微信网络](../../linuxgui/network.hpp)在启动时按固定 MAC 校验第二块网卡，通过 [rtnetlink](https://man7.org/linux/man-pages/man7/rtnetlink.7.html) 把它移入微信自己的网络命名空间，使用单独的 QEMU 用户网络、IPv4 路由和 DNS。应用只看到自身的回环与专用网卡。来宾对常用内网、链路本地、虚拟宿主网关等目的地址设置不可达路由，单独给 NAT 解析器配置路由。微信可直接访问公网，未设置宿主端口转发。GTK 示例与离线机仍只用回环。微信没有模型密钥和 Core 业务接口，窗口合成不会把微信像素或输入交给模型。

## 拖动为什么会回到原位

旧输入循环和画布合成共用线程。重绘期间来不及读取鼠标，evdev 报告 [SYN_DROPPED](https://docs.kernel.org/input/event-codes.html#ev-syn)。丢失按键边界后系统会取消当前手势，撤回临时位置。原来的 QMP 鼠标助手每次暂停 50 毫秒，低频测试掩盖了这个问题。

[输入采集](../../src/display.cpp)现在在降权后单独运行。按设备事件时间顺序把完整输入记录送进有界管道。只有[桌面线程](../../src/protocol_main.cpp)处理焦点、手势、布局和写屏。移动时合并相邻坐标，保留按下、松开、按键和滚轮边界，应用内部的捕获仍交给客户端。吸附点不变时可以省去重绘。拖动期间暂缓复制退场动画缓存，松手刷新。真实溢出仍会取消手势，避免把一次释放误投到其他窗口。

本机为 Intel/AMD 架构，测试分辨率 2560 × 1440，6 vCPU、8192 MiB。Linux 应用入口原来固定软件模拟，现在 x86-64 优先 [WHPX](https://www.qemu.org/docs/master/system/whpx.html)，不能启用时由同一个 QEMU 进程回退 TCG。这里的 ARM64 仍用跨架构软件模拟。以下为临时测时构建的结果，微信和 Orbit 同屏，分别拖动两种窗口，每组记录来宾合成及写屏时间的均值区间。未计入 Windows 显示、显示器刷新或网络等待。

| 运行方式 | 输入采集分离后 | 再优化阴影、采样与拖动缓存后 |
| --- | --- | --- |
| x86-64 WHPX | 8.6–9.3 ms/帧 | 6.4–7.1 ms/帧 |
| x86-64 TCG | 68.9–73.5 ms/帧 | 64.0–67.9 ms/帧 |

使用 0.8 秒内 80、100、200、400 次移动重复拖动 Orbit，原版 TCG 到达目标 0/4，原版加 WHPX 为 2/4，都出现输入溢出。分离采集后两种模式分别为 4/4。另用[高频回归](../../tools/cross/drag_test.py)核对短地址栏、完整 Orbit、微信、原生 Canvas、WebView、设置的实际落点或像素，检查松手后按键以及意外导航。另在临时来宾分别抽测 2,000 组阴影尺寸、位置和裁剪范围，x86-64 与 ARM64 的优化结果都与旧算法逐像素一致。

## 复现与边界

前两条只在离线临时机上运行。后两条使用联网版临时盘，分别复现微信打开时的高频拖动和联网、关机、重启流程。

```powershell
.\AIOS.cmd test-drag all
.\AIOS.cmd linux-test all
.\AIOS.cmd test-drag all --online
.\AIOS.cmd linux-test-online all
```

[联网验收](../../tools/cross/linux_online_test.py)在两种架构上都使用全新的临时盘。

- 检查微信的独立网络空间、内网路由限制、GTK 离线状态。打开微信，检测登录图案，再用 Orbit 访问公开 HTTPS 页面，核对实际文档和显示像素。测试不保存、不解码微信二维码。
- [无特权探针](../../tools/test-linux-profile.h)检查新盘可用空间至少有 60 GiB，并在稀疏测试文件的 5 GiB 偏移处写入标记。确认微信正常退出、独立盘卸载，冷启动后核对标记和机器标识。另检查微信匿名启动生成的非缓存文件仍存在且非空，只取元数据。
- 另起临时机，用合成凭据验证专用端口握手和 `ai off` 清除。还做了一次补充实测，在每种架构的同一台来宾里同时启用该通道、打开微信并让 Orbit 加载 HTTPS 页面。两种情况下提问数都为零。没有使用个人密钥或发送真实模型请求。

在一次 x86-64 无盘测试中，内核在 `/init` 之前报告 `IO-APIC + timer doesn't work`，重跑后通过。首次制盘与无盘断言用的离线辅助机现在只在检测到这条早期内核异常和对应调用栈、且尚未进入用户态时重试一次。不会为格式化错误、测试失败、日常机启动或凭据注入自动重试。

串口排查时先确认 `LINUX profile mounted`、`AIOS: eth0 ready` 和 `LINUX ready`。若见 `net=connecting`，先检查主网络，来宾此时不会接收密钥。若见 `Linux network stage=`，检查第二块网卡和命名空间。关机时应先出现 `LINUX profile unmounted`，再出现 `AIOS: object volume read-only`。输入异常检查 `evdev overrun`。真实账号登录、重登策略、聊天收发、附件、中文输入法、托盘和 Mac UTM 仍需单独验收。
