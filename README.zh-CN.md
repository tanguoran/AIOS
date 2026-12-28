<p align="center"><a href="README.md">English</a>　·　<strong>简体中文</strong></p>

<h1 align="center">AIOS · Living Canvas</h1>
<p align="center"><strong>整台电脑，就是一块白板。</strong></p>
<p align="center">一个基于 Linux 的实验性操作系统。说出你的想法，AI 把它画成能用的工具。用到一半，还能随时改。</p>

<p align="center">
  <a href="https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1"><b>下载预览版</b></a>　·　
  <a href="#启动虚拟机">开始使用</a>　·　
  <a href="#连接-deepseek">设置密钥</a>　·　
  <a href="docs/showcase/README.md">14 个实录用例</a>　·　
  <a href="CONTRIBUTING.md">一起开发</a>
</p>

[![AIOS 来宾实录，写一张京都明信片，给乒乓球决胜局记分，给走时中的计时器换色](docs/showcase/zh/00-living-canvas-zh.gif)](docs/showcase/README.md)

> **“我要做手冲咖啡，给我一张步骤清单，再放个计时器。”**
>
> 做完三步，逐项打勾。把清单拖到旁边，再说“关掉我刚挪过的那张卡”。清单收起来了，计时器还在走。[用 12 秒看完这杯咖啡 →](docs/showcase/zh/13-pour-over-zh.gif)

AI 决定界面长什么样，AIOS 负责保存数据、核对权限、响应每一次点击。你可以让计时器换个配色，倒计时接着走。也可以锁定云端，继续用刚才生成的计算器。

<table>
<tr>
<td width="50%"><a href="docs/showcase/zh/01-offline-math-zh.gif"><img src="docs/showcase/zh/01-offline-math-zh.gif" alt="计算器断开云端后继续运算"></a><br><strong>关掉 AI，接着算。</strong> 算完 7 × 6，再给结果加上 8。</td>
<td width="50%"><a href="docs/showcase/zh/11-orbit-zh.gif"><img src="docs/showcase/zh/11-orbit-zh.gif" alt="网页保持打开，Orbit 控件重新排列"></a><br><strong>“把地址栏做得更适合阅读。”</strong> 页面留在原处，控件换个排法。</td>
</tr>
</table>

[边做边勾的菜谱](docs/showcase/zh/03-cook-along-zh.gif)　·　[东京和伦敦的此刻](docs/showcase/zh/06-two-cities-zh.gif)　·　[只给我一个深色开关](docs/showcase/zh/09-lights-out-zh.gif)　·　[两个文件夹同步](docs/showcase/zh/14-live-folders-zh.gif)　·　[看全部实录](docs/showcase/README.md)

画面录自 QEMU 中运行的 AIOS，做过剪辑、放大和适当加速。部分用例经过追问和调整，每次生成的布局可能不同。可下载中英双语 [GIF](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-GIFs-ZH-EN.zip)、[MP4](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-MP4-ZH-EN.zip) 或 [离线演示页](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-Gallery.html)。

## 启动虚拟机

**v0.0.7-preview.1 是预发布版。** 下表选一个包即可。系统已经安装到可写的 UEFI 磁盘，包含白板、WebView 卡片、Orbit 浏览器、我的文件和 Wayland 终端。电脑上有 QEMU 或 UTM 就能开机，无需编译、WSL 或额外安装来宾组件。没有 API Key 也能离线使用。

| 你的电脑 | 下载 | 完整解压后 |
| --- | --- | --- |
| Windows x64，Intel 或 AMD | [**x86-64 版**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip) | 双击 `Start-AIOS.cmd` |
| Apple Silicon Mac | [**ARM64 版**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip) | 用 UTM 打开 `AIOS-Preview.utm`，点击运行 |

1. 安装带 GTK 和 UEFI 固件的 [Windows 版 QEMU](https://www.qemu.org/download/#windows) 或 [Mac 版 UTM](https://mac.getutm.app/)。随包配置为 **4 核、4 GiB 内存**，建议开启硬件加速。Windows 也能通过 QEMU 模拟运行 ARM64 版。
2. 校验下载包。Windows 在 PowerShell 运行 `Get-FileHash .\AIOS-v0.0.7-preview.1-x86_64.zip`，Mac 在终端运行 `shasum -a 256 AIOS-v0.0.7-preview.1-arm64.zip`，与 [SHA256SUMS](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/SHA256SUMS) 对照。把整个 ZIP 解压到准备长期存放虚拟机的**新文件夹**。
3. 打开表中的启动文件。Windows 若找不到 QEMU，把 `AIOS_QEMU_DIR` 设为 `qemu-system-x86_64.exe` 所在目录。Mac 保留 `.utm` 包的内部目录结构，预设使用 UTM 的 QEMU 后端。
4. 看到[左上角地址栏和底部输入球](docs/learning/evidence/58-desktop.png)就可以开始了。用右上角电源键正常关机，等待虚拟机停止后备份整个文件夹。下次打开**同一台虚拟机**，文件和内容卡片会保留，Orbit 以空地址栏启动。

**手动导入**　新建 x86-64 Q35 或 ARM64 `virt` 虚拟机，启用 UEFI，在这台虚拟机里关闭安全启动。把包内 `.qcow2` 设为首块可写 **VirtIO Block** 磁盘，使用 VirtIO 显卡、随机数设备、键盘、指针和网卡。Mac 可右键 `.utm` → 显示包内容 → `Data`。单张 NAT 网卡供 Orbit 和 DeepSeek 使用，随包启动配置还为 Linux 应用准备了独立网卡。[完整配置与故障排查](docs/learning/58-uefi.md)

两个架构均在 Windows QEMU 中验证，**Apple Silicon 上的 UTM 导入仍待真机验证**。微信等第三方桌面应用需另行安装。预览版建议用测试数据，重要文件请先备份。

## 开机第一分钟

| 试一下 | 看看会发生什么 |
| --- | --- |
| **Ctrl+Alt+T** → 输入 `echo hello > hello.txt` → 输入 `exit` | 打开 **F5 → 我的文件**，双击刚创建的文本预览。这个目录就是终端的 `~`。 |
| **F1** 或左上角地址栏 | Orbit 开启临时单标签会话，默认下载到 `~/下载`。按住 **Shift** 点下载链接可另存为，**Ctrl+J** 查看进度。 |
| **F6** / **F7** | 打开设置或程序坞。拖动卡片让它吸附到网格，鼠标悬停可看到关闭按钮。 |
| **Ctrl+Space** 或点击 **EN** | 在英文、中文拼音、日文罗马字之间轮换。剪贴板只在虚拟机内共享，终端通过 **Ctrl+Shift+C / V** 复制粘贴。 |

[打开文件与安装受支持的 .deb](docs/learning/55-open-apps-terminal.md) · [多张文件夹卡片](docs/learning/53-folder-cards.md) · [输入法与剪贴板](docs/learning/52-input.md)

## 连接 DeepSeek

1. 在 [DeepSeek 开放平台](https://platform.deepseek.com/api_keys) 创建个人 API Key，确认 API 账户有可用额度。实际请求可能产生费用。
2. 在 **AIOS 内**点击顶栏的 **DeepSeek API Key**，或按 **F6 → DeepSeek API Key**。在第一栏手动输入以 `sk-` 开头的完整密钥。这个面板使用英文键盘，不读取宿主机剪贴板。按 **Tab** 换栏，**Ctrl+A** 清空当前栏。
3. 设置一个 **12 到 128 个字符的独立口令**，再输入一次。可用英文字母、数字、空格和可打印的 ASCII 符号。点击 **加密保存并启用**。密钥加密保存在这台虚拟机内。下次开机只需输入独立口令，按 **Esc** 可以跳过解锁。
4. 顶栏显示 **网络已连接** 和 **云端开启** 后，点输入球或按 **/**，试试 `给我一个带按键的计算器`。按 **7 × 6 =** 看结果。保存和解锁不会自动提问，第一次主动发送请求时才验证云端连接。

<details>
<summary>查看设置界面、锁定和更换密钥</summary>

![AIOS 设置中的 API Key、独立口令和重复口令，当前均为空](docs/learning/evidence/58-new-key.png)

**F6 → DeepSeek API Key → 锁定** 会清除本次会话的密钥和对话。要更换密钥，锁定后重新打开面板，点 **移除密钥 → 确认移除**，再重新设置。口令无法找回。要让其他副本也失效，请到 DeepSeek 平台撤销原密钥。

按 **K** 查看共享设置。云端可能收到问题、近期对话、白板摘要和获准的工具结果。口令只保护已保存的密钥，使用过的磁盘和内存快照请勿公开。[存储与授权边界](docs/learning/58-uefi.md)

</details>

## 自己构建

[Windows 构建包](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-build-kit.zip) 含本次发布的源码和两个架构的锁定内核。建议解压到 `D:\AIOS-work` 这样的短路径，在其中的 `AIOS` 目录打开 PowerShell。使用 Windows x64、[7-Zip](https://www.7-zip.org/) 和系统自带的 `curl.exe`、`tar.exe`、`certutil.exe`。首次构建需要联网下载其他工具和依赖。

```powershell
.\AIOS.cmd setup
.\AIOS.cmd portable-build all
.\AIOS.cmd portable-test all
.\AIOS.cmd portable-export all
```

只构建一个架构时，把 `all` 换成 `x86_64` 或 `aarch64`。按最后一条命令打印的路径打开 `out\portable` 下的个人虚拟机目录，保留原始构建盘用于测试。[镜像构建与验收记录](docs/learning/58-uefi.md)

<details>
<summary>从 Git 获取源码，或单独构建 Windows 的 Linux 应用实验版</summary>

```powershell
git clone --depth 1 --branch v0.0.7-preview.1 --config core.autocrlf=false https://github.com/tanguoran/AIOS.git
Set-Location AIOS
```

执行上面四条命令可构建同款便携桌面。要体验独立的 Linux 应用开发环境，请执行 `.\AIOS.cmd setup` 和 `.\AIOS.cmd linux-build x86_64`，后者会下载 Linux 微信。开发版支持将密钥加密保存在 Windows 账户中。运行 `.\AIOS.cmd deepseek set`，等到隐藏输入提示后输入自己的密钥，用 `.\AIOS.cmd deepseek status` 核对。

首次打开 [AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd) 后正常关机，首次为该入口配盘时运行 `.\AIOS.cmd files-init x86_64 --profile linux-online`，再重新打开。这个[实验版](docs/learning/51-linux-online.md)使用单独的磁盘和启动器。预发布 ZIP 直接在来宾中设置密钥。

</details>

### 在 Apple Silicon Mac 上启动

上方的预构建 `AIOS-Preview.utm` 可独立使用。下面只适用于从源码维护现有的 [Mac 日常开发机](docs/learning/32-daily-aios.md)。

1. 按[首次构建](DEVELOPMENT.md#首次构建)准备开发环境。更新旧工程前，先在仓库外配置个人密钥。曾经提交到 Git 的密钥请在服务商处撤销并更换。
2. 新建个人文件时逐条执行以下命令，在编辑器第一行只写密钥，按 **Ctrl+O**、**Enter**、**Ctrl+X** 保存退出。也可通过 `AIOS_KEY_FILE` 指定仓库外、本人所有且权限为 `0600` 的文件。

   ```sh
   mkdir -p "$HOME/.config/aios"
   touch "$HOME/.config/aios/deepseek.key"
   chmod 600 "$HOME/.config/aios/deepseek.key"
   nano "$HOME/.config/aios/deepseek.key"
   ```

3. 在项目根目录执行 `make setup`，正常关闭日常虚拟机后运行 `make utm`，再运行 `./ai.command`。之后双击同一个 [ai.command](ai.command) 即可。

## 一起做下一张卡

[![十张 WebView 卡片在同一块白板上。时钟停住时，秒表还在走](docs/learning/evidence/readme-ten-cards.png)](docs/learning/42-surface-cards.md)

**试试让其中一张卡卡住。** Windows 完成 setup 后运行 `.\AIOS.cmd orbit-build x86_64` 和 `.\AIOS.cmd run-cards x86_64`。这个离线实验使用临时盘、6 核和 8 GiB 内存。让时钟卡住，再操作旁边的秒表和购物清单。

| 你感兴趣的方向 | 从这里开始 |
| --- | --- |
| 设计卡片与交互 | [HTML、CSS 和 SVG 卡片](docs/html-cards.md) · [Canvas 协议](docs/canvas-protocol-0.3.md) |
| 开发系统服务 | [架构](docs/architecture.md) · [系统应用与 Core 能力全集](docs/capabilities.md) · [系统对象](docs/system-objects.md) |
| 在真实硬件上试用 | [提交可复现的问题](https://github.com/tanguoran/AIOS/issues/new)，附架构、虚拟机版本、步骤与预期结果。请先去除私人信息。 |

提交 PR 前请阅读[参与指南](CONTRIBUTING.md)。修改已登记的能力时，同步更新文档和测试。[开发指南](DEVELOPMENT.md) · [研发记录](docs/progress.md)

AIOS 项目代码采用 [MIT 许可证](LICENSE)。随附软件、字体、词典和媒体保留各自的使用条款。[第三方声明](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/THIRD-PARTY-NOTICES.zip)和对应源码随[预发布版](https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1)提供。
