# 55 · 从文件夹打开应用和使用终端

**Windows 原生 QEMU · x86-64 与 ARM64 · 2026-12-28**　从文件夹双击文件，系统按内容和用途选择只读预览或安装确认。安装成功的图形应用和内置终端都在白板上使用独立的 Wayland 窗口。这里的系统能力无需模型在线。

## 先试一次

1. 在工程根目录构建一次 `.\AIOS.cmd linux-build all`。只用一套架构时可将 `all` 换成 `x86_64` 或 `aarch64`。已经有匹配的构建可以跳过。
2. 在已配置 DeepSeek 的 Windows 开发环境，双击 **[AIOS.cmd](../../AIOS.cmd)** 进入日常 WA。或双击 **[AIOS-Linux-Online.cmd](../../AIOS-Linux-Online.cmd)**。ARM64 联网版使用 **[AIOS-Linux-Online-ARM64.cmd](../../AIOS-Linux-Online-ARM64.cmd)**。升级前请在旧窗口用右上角电源键正常关机。
3. 按 **F5 → 我的文件**。若未启用文件卷，请先正常关机，按下表初始化对应入口，再打开同一个入口。已有文件卷直接复用。
4. 用 Orbit 下载可信来源的 Linux 安装包。点 **Ctrl+J** 查看下载进度。回到 **F5 → 我的文件 → 下载**，双击文件，或选中后按 **Enter** / 点 **打开**。若下载时选择了其他目录，请到那个目录打开。
5. 核对包名、版本、架构、预计占用和联网范围。点 **确认安装** 后等待解包完成。点 **打开应用** 立即使用，或点 **完成**，稍后按 **F7 → 全部应用** 打开。再次打开同名包会保留已安装的版本和数据。
6. 用 **Ctrl+Alt+T** 打开终端，输入 `uname -m`、`tty`、`pwd` 和 `id`。输入 `exit` 退出。想保留正在运行的命令时使用最小化。

| 虚拟机 | 第一次为已有对象盘添加文件卷 | Linux 环境 |
| --- | --- | --- |
| 日常 WA，x86-64 | `.\AIOS.cmd files-init x86_64 --profile WA` | 复用匹配的运行环境，启用终端和已安装程序 |
| Linux 联网版，x86-64 | `.\AIOS.cmd files-init x86_64 --profile linux-online` | 另外提供微信及 GTK 示例 |
| Linux 联网版，ARM64 | `.\AIOS.cmd files-init aarch64 --profile linux-online` | 使用 arm64 程序和独立数据 |
| Linux 离线版 | `.\AIOS.cmd files-init x86_64 --profile linux` | 终端和本地安装可用，保持断网 |

初始化前先启动并正常关闭一次目标虚拟机。每个入口和架构有自己的 16 GiB [稀疏文件卷](../file-service.md#在开发机上启用)，按实际写入占用宿主空间。对象盘及微信资料盘独立。另一个入口看不到本入口安装的软件。文件卷未配对时，终端使用临时目录，安装入口不可用。缺少兼容环境时，普通 WA 仍可进入桌面。启动器在发现版本不匹配时提示重新构建。基础版和 W 模式不会因为存在 Linux 构建而自动加载它。

![从 Orbit 下载的 x86-64 安装包与本机确认页](evidence/55-confirm.png)

## 什么文件能打开

| 文件 | 行为 | 限制 |
| --- | --- | --- |
| UTF-8 文本 | 只读，使用滚轮、左右方向键或 Page Up / Page Down 翻页 | 最大 32 MiB。HTML、脚本按文字显示 |
| PNG、JPEG | 按内容解码，等比例缩放 | 最大 32 MiB，单边不超过 8192 像素，总计不超过 1600 万像素 |
| Linux `.deb` | 显示安装确认。取消、Esc 或仅按回车都不会开始安装 | 单包至多 512 MiB，展开总量至多 1.5 GiB，最多 50,000 项 |
| PDF、办公文档和其他不识别的二进制 | 保留原文件，提示当前没有预览 | 未接入外部应用打开任意用户文档的授权机制 |

系统按**虚拟机架构**选择包。Intel / AMD 的 x86-64 选 `amd64`，ARM64 选 `arm64`。元数据是 `all` 时仍要验证图形程序的机器类型。错误架构不会跨架构执行。安装页显示包内声明的名称，名称本身不能证明发布者身份。请从你认可的发布者取得软件。Chrome 与微信等第三方软件适用各自条款。

首版已经用官方 Chrome、Debian NetSurf 和 L3afpad 文本编辑器验证。安装器只接收能在当前只读环境里运行的独立图形程序，保留六个安装位置。不会解析 APT 依赖树、执行包维护脚本、写系统目录、启用守护进程或代理 Snap 安装。已安装程序不自动升级，尚无覆盖升级和卸载界面。删除下载的包不会卸载程序。对依赖专用安装脚本、符号链接、自带绝对路径、额外插件或动态库的包，可能在安装检查或启动时失败。

## 终端

终端进入虚拟机的 Linux 应用环境，普通用户 UID 1012，工作目录 `/home/app`。这是 Bash 的交互式伪终端。串口的 `AIOS >` 用于系统诊断，两边的命令集和访问权限不同。终端没有 Windows 主机路径、宿主剪贴板或其他应用的私有目录。配对可写文件卷后，[文件夹卡片的“我的文件”](57-terminal-home.md)就是此主目录。文件服务的私有版本库和安装区仍在终端之外。

| 操作 | 键盘 |
| --- | --- |
| 打开或唤回 | Ctrl+Alt+T，或 F7 → 全部应用 → 终端 |
| 中断前台命令 | Ctrl+C |
| 复制所选文字、粘贴 AIOS 内部文本 | Ctrl+Shift+C、Ctrl+Shift+V |
| 放大、缩小、复位字号 | Ctrl 加号、Ctrl 减号、Ctrl+0 |
| 退出 Shell | `exit` 或在空行按 Ctrl+D |

在 WA 或 Linux 联网版，可用 `curl -I https://www.debian.org/` 自行检查 HTTPS。实际状态依赖宿主网络。Shell 默认不将历史写入磁盘。关机只保留私有目录里的文件，重启时不会执行上次的命令，也不会恢复进程和滚屏。

要打开或关闭终端，可说“打开终端”或“关闭终端窗口”，由[程序坞与原生窗口服务](56-launcher.md)处理。终端内的命令仍由用户输入。

模型在线时可说“终端改成浅色，字号 16 磅，光标换成竖线”。[工具目录](../capabilities.md#文件打开安装和终端)里 `app.terminal` 只有 `terminal_style`，至少指定一项。

| 参数 | 可选值 |
| --- | --- |
| `theme` | `midnight`、`paper`、`forest`、`solar` |
| `font_size` | 10–28 的整数磅值 |
| `cursor` | `block`、`beam`、`underline` |

外观在本次开机内生效，未指定项保持原值，重启恢复深色、13 磅、块状光标。手动缩放叠加在基础字号上。工具既不能启动 Shell、输入命令或读取输出，也不能安装程序。终端界面由来宾的 GTK 3 和 VTE 实现。参见 [VTE 伪终端子进程接口](https://gnome.pages.gitlab.gnome.org/vte/gtk3/method.Terminal.spawn_async.html)。

![终端内的来宾架构、用户、工作目录、PTY 与联网结果](evidence/55-terminal.png)

## 调用链和数据所有权

| 阶段 | 实现 | 返回的事实 |
| --- | --- | --- |
| 选中与打开 | [文件夹卡片](../../src/folder_cards.cpp) → [打开管理器](../../src/file_open.cpp) → [Core](../../src/server.cpp) → [文件服务](../../src/file_transfer.cpp) | 选中的是稳定节点、父目录、名称、字节数及节点和内容修订。后台读前读后核对当前版本 |
| 传输 | [文件通道](../../src/file_channel.hpp) → [匿名缓冲区](../../src/file_blocks.hpp) | UID 1000 的受信桌面凭原流引用调用 `read.block` 或 `write.block`，单次至多 1 MiB。Core 经专用通道转交 UID 1005，沿用原校验。没有给应用传文件路径或磁盘句柄 |
| 本机安装 | [安装确认页](../../src/file_paint.hpp) → [私有消息](../../src/app_install.hpp) → [aios-apps](../../linuxgui/installer.cpp) | 无网的 UID 1019 先检查封存的快照。确认时重查原节点修订，再凭本轮令牌解包。暂存区检查完成后一次性发布应用目录 |
| 启动与重开 | [程序坞](../../src/window_manager.hpp) → [Linux 窗口管理](../../src/linux_host.cpp) → [启动器](../../linuxgui/launch.cpp) → [Wayland](../../linuxgui/bridge.c) | 目录已发布、进程已启动、首个表面呈现是三个不同结果。已打开的窗口优先恢复，冷启动只读安装目录，不自动运行 |
| 终端外观 | [模型目录](../../src/conversation_mcp.cpp) → [会话回执](../../src/conversation.cpp) → [兼容进程](../../linuxgui/bridge.c) → [VTE](../../linuxgui/terminal.c) | 仅传三项外观值。确认写入本次会话设置才返回 `committed`。窗口是否显示及样式是否真正更新另看来宾像素 |

系统镜像只读。第三方应用的安装树和主目录位于文件卷的私有区，不出现在“我的文件”根目录中。每个槽位有独立 UID、挂载、进程和网络命名空间。启动时只将对应已安装程序树只读映射为 `/app`，只将该用户目录映射为 `/home/app`。终端和已安装应用在联网入口使用单独的虚拟网卡，允许公网 IPv4，阻断直达常见私网、链路本地、虚拟网关等目的地址。不同应用的网络没有共享给安装服务。微信仍使用自己的 64 GiB 资料盘。

安装器按 [Debian 二进制包格式](https://manpages.debian.org/unstable/dpkg-dev/deb.5.en.html)读取元数据和文件。只展开允许目录的普通文件，忽略链接，拒绝路径穿越和特殊设备，去掉提权位。只解析 [Desktop Entry 的 Exec](https://specifications.freedesktop.org/desktop-entry-spec/latest/exec-variables.html) 中无需解释器的受限入口，允许省略单个文件或 URL 占位符。还可以按包名查找对应的 `usr/bin` 文件。Chrome 指向其包内实际 ELF，避开分发脚本。校验 ELF 机器类型与直接依赖库，不在检查阶段执行包代码。安装器不验证发布者签名。测试用固定来源的完整字节比对只适用于验收样本。

### 失败时从哪里查

- 在 WA 中没有终端或无法使用安装服务，先检查构建是否匹配。执行 `.\AIOS.cmd linux-build all` 刷新后重新启动相同入口。没有文件卷时按照上表配对。
- 若提示架构不匹配，按虚拟机目标重新取得包。提示共享库缺失时，请先核查程序的直接依赖。安装器不会从软件源自行补齐依赖。
- 在本机开发用串口，`files status` 用来确认卷状态。检查 `APPS installer ready`、`LINUX ready`、`LINUX process`、`LINUX presented` 和 `LINUX exit`。日志只报告角色、槽位号与状态。终端命令、滚屏、用户文件正文和包的本地路径不进入这些诊断。
- 安装成功后缺少图形窗口，检查运行库、当前包的 Wayland 支持和进程退出状态。在白板上关窗属于向客户端发正常关闭请求。关闭浏览器不卸载软件。

## Windows 临时来宾验收

使用全新的临时对象盘和文件卷。Linux 联网版另用临时微信盘。未操作个人虚拟机、未登录浏览器账号、未提交云端请求。外观走模拟工具调用，窗口和 Shell 走真实来宾。

| 检查 | x86-64 | ARM64 |
| --- | --- | --- |
| Orbit 下载官方 Chrome 159.0.8154.112-1，重启断网逐字节比对，再安装并呈现首次启动条款 | 日常 WA，151,773,312 字节 | Linux 联网版，141,972,020 字节 |
| Chrome 首次联网，正常退出并关机，从 F7 再次打开并访问 Debian 官网 | WA，两次通过 | Linux 联网版，两次通过 |
| WA 用 Orbit 从 Debian 下载 NetSurf，断网逐字节核对，安装并打开公开 HTTPS 网页 | 1,491,120 字节 | 1,387,572 字节 |
| 两个入口挂载文件卷、启动终端服务、合成密钥握手和注销，无模型请求、无应用自启 | 通过 | 通过 |
| 分别在 WA、Linux 联网版启动官方 Chrome 及 NetSurf | 两入口通过 | 两入口通过 |
| 终端交互、普通 UID、HTTPS 和重启后读回私有文件 | 两入口通过 | 两入口通过 |
| 终端工具拒绝命令、修正参数、接收回执、实时变色，关窗时只改光标，再打开保留配色 | 通过 | 通过 |
| 独立基础版，中文文本翻页、PNG、JPEG、二进制拒绝和未接入安装器的提示 | 通过 | 通过 |
| Linux 版，无效包、错误架构、越界路径、取消、重装不覆盖、F7 重启后打开 | 通过 | 通过 |
| 再次打开同一包恢复最小化窗口，保留同一进程，再安装 L3afpad 并启动第二个应用 | 通过 | 通过 |
| 终端 Ctrl+C、选取和双向剪贴板、缩放与复位、正常退出后重新唤起 | 通过 | 通过 |
| WA 同时启动 NetSurf、L3afpad 和终端，检查各自公网路由，三个私有目录写入同名标记后重启，各自读回原值 | 通过 | 通过 |
| 联网版，空槽位待命，终端和微信各自重启读回私有标志，微信登录页与 Orbit 公开 HTTPS 同屏 | 通过 | 通过 |

![ARM64 独立临时机中的 Chrome 正在显示 Debian 网站](evidence/55-arm64-chrome.png)

在 x86-64 的独立 WA 来宾里，首次运行时关闭可选的默认浏览器及使用数据选项，跳过账号登录，访问 Debian 网站后退出 Chrome。重启 AIOS 只恢复文件夹，程序坞保留安装项。用户从 F7 手动打开 Chrome 后，首次启动的选择仍然有效。测试盘随后由测试流程释放。

![x86-64 的独立临时机重启后，从 F7 手动打开 Chrome](evidence/55-chrome-reboot.png)

### 复现

```powershell
.\AIOS.cmd linux-build all
.\AIOS.cmd test-capabilities
.\AIOS.cmd build all
.\AIOS.cmd test-apps all --base
.\AIOS.cmd test-apps all
.\AIOS.cmd test-apps all --online
.\AIOS.cmd test-apps all --web
.\AIOS.cmd linux-test-online all
.\AIOS.cmd test-mcp all
```

[应用验收脚本](../../tools/cross/apps_test.py)的普通来宾断网，宿主按锁文件准备测试用 NetSurf 与 L3afpad。`--base` 单独验证基础版的文件预览，不需要 Linux 兼容环境或第三方安装包。加 `--online` 后测试两个联网入口，`--web` 单独从 Orbit 下载测试包、在另一轮断网启动中核对后再安装，此时用 `--online` 选择 Linux 联网版。默认使用 Debian 测试包。

`test-apps all --online` 在原版 WA 验收后，额外用[临时检查程序](../../tools/test-linux-profile.h)验证安装应用和终端的私有目录、用户及网卡。它仅装入测试机，并在两次启动之间保留同一块临时盘。检查标记和代码都不会写入日常镜像。

Chrome 属可选验收。自行从 [Google 的官方渠道](https://support.google.com/chrome/answer/95346?co=GENIE.Platform%3DDesktop&hl=en)取得符合条款且与脚本固定摘要一致的包，分别放在 `.cache/win/native/google-chrome-stable_current_amd64.deb` 和 `.cache/win/native/google-chrome-stable_current_arm64.deb`。包和浏览器用户数据均不进仓库、基础镜像或开发发布包。上游若下架固定版本，应复核新版本、包摘要、入口与依赖，再更新验收样本。

```powershell
.\AIOS.cmd test-apps x86_64 --web --chrome
.\AIOS.cmd test-apps aarch64 --web --online --chrome
.\AIOS.cmd test-apps all --online --chrome
```

这三条命令止于核对真实的 Chrome 首次启动窗口，不代用户接受条款。另行获准的公网实测在临时机内接受条款、跳过登录，使用普通键鼠访问网页。没有在 Mac UTM、实体机或其他发行版上验收。
