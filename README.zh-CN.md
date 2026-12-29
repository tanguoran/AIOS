<p align="center"><a href="README.md">English</a>　·　<strong>简体中文</strong></p>

<h1 align="center">AIOS · Living Canvas</h1>
<p align="center"><strong>整台电脑，就是一块白板。</strong></p>
<p align="center">一个基于 Linux 的实验性操作系统。说出你的想法，AI 把它画成能用的工具。用到一半，还能随时改。</p>

<p align="center">
  <a href="https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip"><strong>↓ 下载 Windows 版 · x86-64 ZIP · 555 MiB</strong></a><br>
  <a href="https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip"><strong>↓ 下载苹果芯片 Mac 版 · ARM64 ZIP · 535 MiB</strong></a>
</p>

<p align="center">
  <a href="https://github.com/tanguoran/AIOS/releases/latest">最新发布</a>　·　
  <a href="#启动虚拟机">启动步骤</a>　·　
  <a href="#连接-deepseek">设置密钥</a>　·　
  <a href="#14-个实录用例">14 个演示</a>　·　
  <a href="CONTRIBUTING.md">参与开发</a>
</p>

[![四次输入做出京都明信片、行李清单和时钟，勾选相机和胶卷，再把时钟数字往下挪](docs/showcase/zh/00-living-canvas-zh.gif)](docs/showcase/zh/00-living-canvas-zh.gif)

**四次输入，搭出一张京都行前白板。** 从一张能写字的明信片开始，旁边放上行李清单和时钟。月亮挡住了数字？再说一句“把时间往下挪一点”。相机和胶卷还勾着，时钟继续走。

[看四句输入原文](docs/showcase/README.md#00-京都行前白板-packing-for-kyoto) · [看另外 14 个用例 ↓](#14-个实录用例)

## 启动虚拟机

下载 **v0.0.7-preview.1** 时，在下表选一个包即可。系统已经安装到可写的 UEFI 磁盘，包含白板、WebView 卡片、Orbit 浏览器、我的文件和 Wayland 终端。电脑上有 QEMU 或 UTM 就能开机，无需编译、WSL 或额外安装来宾组件。没有 API Key 也能离线使用。

| 你的电脑 | 下载 | 完整解压后 |
| --- | --- | --- |
| Windows x64，Intel 或 AMD | [**x86-64 版**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip) | 双击 `Start-AIOS.cmd` |
| Apple Silicon Mac | [**ARM64 版**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip) | 用 UTM 打开 `AIOS-Preview.utm`，点击运行 |

1. 安装带 GTK 和 UEFI 固件的 [Windows 版 QEMU](https://www.qemu.org/download/#windows) 或 [Mac 版 UTM](https://mac.getutm.app/)。随包配置为 **4 核、4 GiB 内存**，建议开启硬件加速。Windows 也能通过 QEMU 模拟运行 ARM64 版。
2. 校验下载包。Windows 在 PowerShell 运行 `Get-FileHash .\AIOS-v0.0.7-preview.1-x86_64.zip`，Mac 在终端运行 `shasum -a 256 AIOS-v0.0.7-preview.1-arm64.zip`，与 [SHA256SUMS](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/SHA256SUMS) 对照。把整个 ZIP 解压到准备长期存放虚拟机的**新文件夹**。
3. 打开表中的启动文件。Windows 若找不到 QEMU，把 `AIOS_QEMU_DIR` 设为 `qemu-system-x86_64.exe` 所在目录。Mac 保留 `.utm` 包的内部目录结构，预设使用 UTM 的 QEMU 后端。
4. 看到[左上角地址栏和底部输入球](docs/learning/evidence/58-desktop.png)就可以开始了。用右上角电源键正常关机，等待虚拟机停止后备份整个文件夹。下次打开**同一台虚拟机**，文件和内容卡片会保留，Orbit 以空地址栏启动。

**手动导入**　新建 x86-64 Q35 或 ARM64 `virt` 虚拟机，启用 UEFI，在这台虚拟机里关闭安全启动。把包内 `.qcow2` 设为首块可写 **VirtIO Block** 磁盘，使用 VirtIO 显卡、随机数设备、键盘、指针和网卡。Mac 可右键 `.utm` → 显示包内容 → `Data`。单张 NAT 网卡供 Orbit 和 DeepSeek 使用，随包启动配置还为 Linux 应用准备了独立网卡。[完整配置与故障排查](docs/learning/58-uefi.md)

两个架构均在 Windows QEMU 中验证，**Apple Silicon 上的 UTM 导入仍待真机验证**。微信等第三方桌面应用需另行安装。建议先用测试数据体验，重要文件请提前备份。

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

### 开发版新增的白板操作和输入方式

以下功能需用当前源码构建。上方下载的预览镜像保持发布时的版本。

| 想做的事 | 在 AIOS 中操作 |
| --- | --- |
| [整理白板](docs/learning/60-arrange.md) | 点顶栏 **整理** 或按 `F8` 均衡排列。点旁边的箭头或按 `Ctrl+F8` 选择分栏、分行或突出主窗。关闭「自适应大小」后本次只移动卡片。`Shift+F8` 撤销。 |
| 给主窗口多留空间 | 展开 Orbit 后对 AI 说“整理白板，Orbit 放右边，占六成”。收起的小地址栏会留在原位。 |
| 说出问题 | 长按输入球约半秒，看到聆听提示后松手。说完停顿约一秒，系统会把语音交给 DeepSeek 转写并自动提交。按 Esc 取消。 |
| 找到公开来源 | 云端开启后尝试“搜索 Python 官方下载页，给我来源”。点开回答卡，点击来源复制链接。 |
| 提问文档或图片 | 在输入框点 `+`，或在“我的文件”选中一份资料，点“问 AI”。检查文件名后提交，整份附件会发给云端。 |
| 听回答 | 来宾默认自动朗读。普通话使用 Ekho，英文和日文使用 eSpeak NG。点“停止朗读”中断。按 `F6`，在“个人 AI”中分别设置搜索与朗读。 |

卡片四条边跟随整数网格。不同分辨率可容纳的网格数不同。详见[几何、格式与隐私说明](docs/learning/59-grid-and-media.md)。

## 14 个实录用例

实录保留了完整的 AIOS 桌面。你可以看到输入英文请求、发送给 DeepSeek 和实际使用工具的过程。字幕概括了请求，长等待已剪短，部分操作有加速。点动图看原尺寸，双语对照页可展开输入原文。

本页展示新版实录。下方的 GIF 合集、MP4 和离线演示页保留了发布时的剪辑。

[双语对照](docs/showcase/README.md) · [下载 GIF 合集](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-GIFs-ZH-EN.zip) · [MP4 合集](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-MP4-ZH-EN.zip) · [离线演示页](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-Gallery.html)

[手冲咖啡](#一杯手冲咖啡和两张卡) · [专注钟](#换色不停表) · [食谱](#会记进度的回锅肉菜谱) · [明信片](#一张能写字的京都明信片) · [文件夹](#给选片留五分钟)<br>
[记分牌](#从九平打到决胜分) · [计算器](#断开云端也能算) · [秒表](#哪一圈更快) · [双城时钟](#让两座城市的时间都显示完整) · [轨道](#月亮绕着谁转) · [呼吸球](#六秒一轮的星空呼吸球)<br>
[深色模式](#只要一个深色开关) · [程序坞](#把程序坞排成两列) · [浏览器](#给-orbit-换个阅读布局)

### 一杯手冲咖啡和两张卡

“给我一张手冲清单，再放个三分钟计时器。” 勾完三步，把清单往下拖。再说“只关掉我刚拖过的清单”。

[![拖动并关闭手冲咖啡清单，旁边的三分钟计时器继续走](docs/showcase/zh/13-pour-over-zh.gif)](docs/showcase/zh/13-pour-over-zh.gif)

### 换色不停表

“底色换成靛蓝，圆环用金色，继续计时。” 看看换完颜色还剩几分钟，刚才的等待也算在内。

[![给专注钟换上靛蓝和金色，倒计时没有重置](docs/showcase/zh/02-live-redesign-zh.gif)](docs/showcase/zh/02-live-redesign-zh.gif)

### 会记进度的回锅肉菜谱

“把回锅肉写成中文四步清单，配上进度条。” 逐项打勾，关窗后按 **F3**，四步都还记着。

[![关掉回锅肉菜谱，按 F3 重新打开，四步仍然全部勾选](docs/showcase/zh/03-cook-along-zh.gif)](docs/showcase/zh/03-cook-along-zh.gif)

### 一张能写字的京都明信片

“上面画京都的日落，下面留给我写字。” 写下六点见和带胶卷的提醒，关掉再按 **F3**。

[![把备忘录变成京都明信片，写下约定，重新打开后文字还在](docs/showcase/zh/07-kyoto-postcard-zh.gif)](docs/showcase/zh/07-kyoto-postcard-zh.gif)

### 给选片留五分钟

“在这两个文件夹下方放一个五分钟计时器。” 断开云端，手动收藏左侧的调色笔记，右侧收藏夹从三项变成四项。

[![AI 在两个文件夹下方添加五分钟计时器，手动收藏调色笔记后右侧从三项变成四项](docs/showcase/zh/14-live-folders-zh.gif)](docs/showcase/zh/14-live-folders-zh.gif)

### 从九平打到决胜分

“做个乒乓球记分牌，从九平开始。” 薄荷绿对珊瑚红。打到 11 平，绿方连拿两分。

[![点按乒乓球记分牌，从 9 平打到 13 比 11](docs/showcase/zh/04-match-point-zh.gif)](docs/showcase/zh/04-match-point-zh.gif)

### 断开云端也能算

“做一台深蓝色计算器，运算键用橙色。” 断开云端，按 **7 × 6 =**，再按 **+ 8 =**。

[![断开云端后，计算器算出 7 × 6，再加 8 得到 50](docs/showcase/zh/01-offline-math-zh.gif)](docs/showcase/zh/01-offline-math-zh.gif)

### 哪一圈更快

“做个黑黄赛车秒表，能记最近两圈。” 按下计圈键，比较 **4.443 秒** 和 **5.468 秒**，然后清零。

[![用秒表记录两圈，比较 4.443 秒和 5.468 秒](docs/showcase/zh/08-lap-timer-zh.gif)](docs/showcase/zh/08-lap-timer-zh.gif)

### 让两座城市的时间都显示完整

“东京和伦敦各放一张时钟。” 秒数挤到下一行了，再说一句“把数字调小”。断开云端，两张钟继续走。

[![请 AI 缩小换行的数字，东京和伦敦的时钟断开云端后继续走时](docs/showcase/zh/06-two-cities-zh.gif)](docs/showcase/zh/06-two-cities-zh.gif)

### 月亮绕着谁转

“把太阳、地球和月亮的运动画出来。” 先盯住蓝色的地球，再看白色的月球。距离和速度为示意。

[![地球绕太阳运行，月球同时绕地球运行](docs/showcase/zh/05-two-orbits-zh.gif)](docs/showcase/zh/05-two-orbits-zh.gif)

### 六秒一轮的星空呼吸球

“画一颗缓慢起伏的青色光球。” 再加上金色细环和星光。最后六秒按原速播放，跟着它呼吸一轮。

[![白板上的呼吸球用三秒放大、三秒收回](docs/showcase/zh/12-starry-breath-zh.gif)](docs/showcase/zh/12-starry-breath-zh.gif)

### 只要一个深色开关

“我只要深色模式那一个开关。” 点几次，再按 **F6** 看完整设置，两处状态一致。

[![单独放在白板上的深色开关与完整设置面板保持同步](docs/showcase/zh/09-lights-out-zh.gif)](docs/showcase/zh/09-lights-out-zh.gif)

### 把程序坞排成两列

“程序坞排成两列，点缀一点紫色。” 先点开系统设置，再从同一个程序坞启动 Orbit。

[![用紫色双列程序坞打开设置和 Orbit](docs/showcase/zh/10-app-dock-zh.gif)](docs/showcase/zh/10-app-dock-zh.gif)

### 给 Orbit 换个阅读布局

“把 Orbit 切换到阅读布局。” 起始页还在。试着输入地址，先不提交，关掉会话后只留下一个空地址框。

[![Orbit 起始页换上阅读工具栏，输入地址后关窗，留下一个空地址框](docs/showcase/zh/11-orbit-zh.gif)](docs/showcase/zh/11-orbit-zh.gif)

[启动虚拟机](#启动虚拟机) · [自己构建](#自己构建)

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

首次打开 [AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd) 后正常关机，首次为该入口配盘时运行 `.\AIOS.cmd files-init x86_64 --profile linux-online`，再重新打开。这个[实验版](docs/learning/51-linux-online.md)使用单独的磁盘和启动器。从发布页下载的系统镜像可以直接在 AIOS 内设置密钥。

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

AIOS 项目代码采用 [MIT 许可证](LICENSE)。随附软件、字体、词典和媒体保留各自的使用条款。[第三方声明](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/THIRD-PARTY-NOTICES.zip)和对应源码随[发布包](https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1)提供。
