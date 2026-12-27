<h1 align="center">AIOS · Living Canvas</h1>

<p align="center">
  <strong>整台电脑，就是一块白板。<br>The entire computer is a whiteboard.</strong>
</p>

<p align="center">
  一个基于 Linux 的实验性操作系统，让 AI 把回答变成你能直接操作的工具。<br>
  An experimental Linux OS where AI turns answers into tools you can use, change and keep.
</p>

<p align="center">
  <a href="#关掉-ai-之后">简体中文</a> ·
  <a href="#after-the-ai-disconnects">English</a> ·
  <a href="CONTRIBUTING.md">参与开发 / Contribute</a> ·
  <a href="LICENSE">MIT</a>
</p>

<p align="center">
  <a href="#启动完整的-aios-虚拟机">启动完整虚拟机</a> ·
  <a href="#2-配置自己的-deepseek-api-key">配置 API Key</a> ·
  <a href="#在-apple-silicon-mac-上启动">Mac 启动</a><br>
  <a href="#start-the-full-aios-vm">Start the full VM</a> ·
  <a href="#2-add-your-own-deepseek-api-key">Add your API key</a> ·
  <a href="#start-on-an-apple-silicon-mac">Start on Mac</a>
</p>

![AIOS 在 QEMU 中运行十张独立卡片。时钟停住时，秒表仍在走，购物清单已勾选第一项。Ten WebViews in QEMU. The stopwatch runs and the first item is checked off while the clock is frozen.](docs/learning/evidence/readme-ten-cards.png)

<p align="center">
  时钟停住了，秒表还在走。<a href="#先试试把时钟卡住">试试离线演示 →</a><br>
  The clock is frozen. The stopwatch is still running. <a href="#try-freezing-the-clock">Run the offline demo →</a>
</p>

## 关掉 AI 之后

> “给我一个带按键的计算器。”

DeepSeek 在白板上画出了计算器。我们在来宾控制台执行 `ai off`，等系统确认密钥已清除，才开始按键。按下 **7 × 6 =**，[屏幕显示 42](docs/learning/evidence/48-calculator-42.png)。接着按 **+ 8 =**，[变成了 50](docs/learning/evidence/48-calculator-50.png)。

模型设计了按键和显示区。你每按一次键，负责计算的都是 AIOS 的[本地服务](src/calculator.hpp)。另一次实验中，我们让 AI [把数字键改成蓝色](docs/learning/evidence/48-edit-settings.png)。按钮换了颜色，显示屏上的 42 还在。

**应用提供能力，AI 创造界面，操作系统管理数据和运行环境。**

| 你想做什么 | 在白板上接着做 |
| --- | --- |
| [“给我一份回锅肉步骤清单，再放一个 15 分钟倒计时。”](docs/learning/43-ai-web-cards.md) | 勾掉前两步，再说“把剩下的步骤放大”。[看看改完的样子](docs/learning/evidence/43-edited.png) |
| [“把浏览器的地址栏挪到底部。”](docs/learning/35-native-canvas.md) | Orbit 保留当前网页。你可以继续阅读，或把工具栏重新排一遍。 |
| [“我想打开深色模式。”](docs/learning/48-settings-keypad.md) | 白板上出现一个真正的系统开关，点一下才切换。要看完整设置，按 **F6**。 |

备忘录、清单和计时器由 [Core 和 SQLite](docs/system-objects.md) 保存。关掉卡片，计时器继续走。正常关机后，用同一架构和模式启动，[留下的内容卡片会回来](docs/learning/49-desktop-restore.md)。Orbit 的临时网页会话在关机时结束。

### 启动完整的 AIOS 虚拟机

**已经构建并配好密钥？** 在 Windows 上双击项目根目录的 **[AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd)**。这个入口同时提供 Living Canvas、DeepSeek、Orbit、程序坞和 Linux 原生应用。下方的十卡演示可以跳过。

#### 1. 首次准备和构建

以 Intel / AMD 电脑为例。准备好 Windows x64、Git、7-Zip 和网络连接，打开 PowerShell。使用 Windows 自带的 `curl.exe`、`tar.exe` 和 `certutil.exe`，无需 WSL 或另装 Python。

首次下载时只取 `dev/windows-cross` 的最新版本。已有该分支时，直接在项目根目录打开 PowerShell，跳过这两行。

```powershell
git clone --depth 1 --branch dev/windows-cross --config core.autocrlf=false https://github.com/tanguoran/AIOS.git
Set-Location AIOS
```

依次运行下面两条命令，等每条成功后再继续。`setup` 准备本地工具，`linux-build` 会一并构建 AIOS、Orbit 和 Linux 应用环境，并下载 Linux 版微信。首次下载和编译需要一些时间。

```powershell
.\AIOS.cmd setup
.\AIOS.cmd linux-build x86_64
```

#### 2. 配置自己的 DeepSeek API Key

1. 登录 [DeepSeek 开放平台](https://platform.deepseek.com/api_keys)，在 **API Keys** 页面创建并复制自己的密钥。确认账户可用且余额充足。
2. 在项目根目录的 PowerShell 中运行下面的命令。**等密钥提示出现后，再粘贴以 `sk-` 开头的完整密钥，按 Enter 确认。** 输入时不显示字符是正常的。不要把密钥写在命令里、发到聊天框或存进仓库。

   ```powershell
   .\AIOS.cmd deepseek set
   ```

3. 看到「已验证 deepseek-flash 并保存本机设置」后，运行 `.\AIOS.cmd deepseek status`，确认显示「DeepSeek Flash 本机配置已保存」。配置时只查询模型列表，不会自动提问。

Windows 使用当前用户的 DPAPI 加密保存密钥，配置按项目路径区分。换密钥、换用户或移动目录后，重新运行 `.\AIOS.cmd deepseek set`。要移除本机配置，先正常关机，再运行 `.\AIOS.cmd deepseek forget`。要让密钥本身失效，请在开放平台撤销。

#### 3. 开机、验证和关机

1. 双击 **[AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd)**，或在 PowerShell 运行 `.\AIOS-Linux-Online.cmd`。首次开机会创建独立的微信数据盘，虚拟容量 64 GiB，按需占用磁盘空间。以后仍用同一入口，无需每次构建或输入密钥。
2. 等白板顶栏同时显示 **网络已连接** 和 **云端开启**。有网络却没开启 AI 时，先检查 `.\AIOS.cmd deepseek status`。若显示「未保存」，正常关机、完成第 2 步再重启。没有密钥时，启动器会跳过 AI，Orbit 和微信仍可联网。若显示「已保存」，检查启动终端的[连接提示](docs/learning/33-windows-cross.md#一键连接-deepseek-flash)。
3. 点底部小球或按 `/`，输入 `Give me a calculator with buttons` 并回车。出现计算器后试按 **7 × 6 =**，结果应为 **42**。这次提问可能计费。问题、近期对话、窗口摘要和获准的工具结果可能发给 DeepSeek，按 **K** 查看共享范围。
4. 左上角输入网址，按 Enter 打开 Orbit，或按 **F1** 展开浏览器。按 **F7** 打开程序坞，点绿色微信图标。按 **F6** 打开设置。[已验证到微信扫码登录页](docs/learning/51-linux-online.md)。
5. 点 AIOS 右上角的电源按钮，确认关机，等 QEMU 退出。同一架构、同一入口会恢复内容卡片。微信资料和 AIOS 对象分盘保存，Orbit 下次从空地址栏开始。

| 其他启动方式 | 在项目根目录操作 |
| --- | --- |
| 完整版，单次不连接 AI | `.\AIOS.cmd run-linux x86_64 --online --no-deepseek` |
| ARM64 完整版 | 先运行 `.\AIOS.cmd linux-build aarch64`，再双击 [AIOS-Linux-Online-ARM64.cmd](AIOS-Linux-Online-ARM64.cmd) |
| 只用白板和 Orbit | 已有 x86-64 构建时，首次配置并启动可双击 [AIOS-DeepSeek.cmd](AIOS-DeepSeek.cmd)。已配置密钥时双击 [AIOS.cmd](AIOS.cmd)，手动浏览用 [AIOS-Orbit.cmd](AIOS-Orbit.cmd)。[更多启动选项](docs/learning/33-windows-cross.md) |

#### 在 Apple Silicon Mac 上启动

1. 登录 [DeepSeek 开放平台](https://platform.deepseek.com/api_keys)，创建自己的 API Key。**旧版 Mac 用户请在拉取更新前先准备好外部密钥。** 如果旧密钥曾提交到 Git，请先在平台撤销并换新。启动器已停止查找仓库里的密钥文件。
2. 在 Mac 终端逐行执行下列命令。把密钥单独放在文件第一行，按 **Ctrl+O**、**Enter** 保存，按 **Ctrl+X** 退出。已设置 `AIOS_KEY_FILE` 时，该变量指定的仓库外文件路径优先，文件须归本人所有、权限为 `0600`。

   ```sh
   mkdir -p "$HOME/.config/aios"
   touch "$HOME/.config/aios/deepseek.key"
   chmod 600 "$HOME/.config/aios/deepseek.key"
   nano "$HOME/.config/aios/deepseek.key"
   ```

3. 按[首次构建指南](DEVELOPMENT.md#首次构建)准备 Xcode 命令行工具、Python 和 UTM。在项目根目录运行 `make setup`，确认来宾已关机，再运行 `make utm`。
4. 运行 [`./ai.command`](ai.command)，等顶栏显示「云端开启」。以后双击同一个文件即可。[Mac 日常机](docs/learning/32-daily-aios.md)使用 UTM 和 Orbit，Linux 应用联网实验目前在 Windows QEMU 上验证。

### 先试试把时钟卡住

在 Windows x64 上安装 Git 和 7-Zip，检出 [dev/windows-cross](https://github.com/tanguoran/AIOS/tree/dev/windows-cross) 分支，在仓库根目录打开 PowerShell。首次构建需要联网。演示机使用原生 QEMU，分配 6 个虚拟 CPU 和 8 GiB 内存，无需 WSL 或 API Key。

```powershell
.\AIOS.cmd setup
.\AIOS.cmd orbit-build x86_64
.\AIOS.cmd run-cards
```

1. 点左上角 **World Time** 卡片里的红点。这张卡会停止响应 12 秒。
2. 趁它停住，点 **Start timer** 启动秒表，再点 **Pack next item** 勾掉一项食材。
3. 等时钟恢复，点 **Change city**。看看哪几张卡片的圆点变绿了。

这就是上图的[十卡隔离实验](docs/learning/42-surface-cards.md)。每张卡片有独立的 WebView。演示使用固定样例和临时盘，退出后不保留更改。

### 一起来做

**你每天都会一起打开哪三个窗口？** 如果把它们合成一张卡片，你会留下哪些信息和按钮？[画张草图给我们看](https://github.com/tanguoran/AIOS/issues/new)。一次问题复现、一段翻译也能成为第一份贡献。

想改代码？先看看[计算器上的「7」是怎么工作的](CONTRIBUTING.md#one-key)。从[按钮绑定](src/service_bindings.hpp)到 [WebKit 卡片](orbit/card_services.cpp)处理点击，再到 [C++ Core](src/service_records.hpp)保存结果，你可以在虚拟机里跟完全程。也欢迎一起测小屏拖动、改进键盘操作、验证 ARM64 和 Mac 上的表现。

[贡献指南](CONTRIBUTING.md) · [系统与应用能力全集](docs/capabilities.md) · [Agent 与 MCP](docs/agent-architecture.md) · [系统架构](docs/architecture.md) · [开发手册](DEVELOPMENT.md) · [路线图](docs/roadmap.md)

---

## After the AI disconnects

> “Give me a calculator with buttons.”

DeepSeek drew a calculator on the desktop. We ran `ai off` in the guest console and waited for AIOS to clear the key. **Then** we pressed **7 × 6 =**. The display showed [42](docs/learning/evidence/48-calculator-42.png). We kept going with **+ 8 =** and got [50](docs/learning/evidence/48-calculator-50.png).

The model designed the keypad and display. A [local service](src/calculator.hpp) handles every calculation. In a separate run, we asked the model to [turn the number keys blue](docs/learning/evidence/48-edit-settings.png). The keys changed color. The display still read 42.

**Apps expose capabilities. AI designs the interface. The OS manages the data and runtime.**

| Ask for something | What you can do next |
| --- | --- |
| [“Show me a recipe checklist and a 15-minute timer.”](docs/learning/43-ai-web-cards.md) | Check off two steps. Ask for larger text on the remaining ones. [See the edited card.](docs/learning/evidence/43-edited.png) |
| [“Move the address bar to the bottom.”](docs/learning/35-native-canvas.md) | Keep reading the same page in Orbit while the controls change around it. |
| [“I want dark mode.”](docs/learning/48-settings-keypad.md) | A single system switch appears. Click it to change the theme, or press **F6** for the full settings card. |

[Core and SQLite](docs/system-objects.md) keep notes, checklists and timers on the guest disk. Close a timer card and the countdown continues. Shut down normally and boot the same architecture and profile to [restore your open content cards](docs/learning/49-desktop-restore.md). Orbit starts a fresh browsing session.

### Start the full AIOS VM

**Already built it and saved your key?** Double-click **[AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd)** in the project folder on Windows. It brings up Living Canvas, DeepSeek, Orbit, the Dock and native Linux apps together. You can skip the ten-card demo.

#### 1. Get the code and build once

These steps assume an Intel or AMD PC running Windows x64. Install Git and 7-Zip, get online and open PowerShell. Setup uses the built-in `curl.exe`, `tar.exe` and `certutil.exe`. You can leave WSL and system Python uninstalled.

For a fresh checkout, download the latest snapshot of `dev/windows-cross`. If you already have this branch, open PowerShell in the project folder and skip these two lines.

```powershell
git clone --depth 1 --branch dev/windows-cross --config core.autocrlf=false https://github.com/tanguoran/AIOS.git
Set-Location AIOS
```

Run these commands one at a time. Wait for each to finish successfully. `setup` installs the project tools. `linux-build` builds AIOS, Orbit and the Linux app environment together and downloads WeChat for Linux. Allow time for the first download and build.

```powershell
.\AIOS.cmd setup
.\AIOS.cmd linux-build x86_64
```

#### 2. Add your own DeepSeek API key

1. Sign in to the [DeepSeek API platform](https://platform.deepseek.com/api_keys). Create and copy a personal key under **API Keys**. Check that your API account has credit.
2. Run the following command in PowerShell at the project root. **Wait for the hidden prompt, paste the entire key starting with `sk-` and press Enter.** No characters will appear as you paste. Keep the key out of command arguments, chat messages and the repository.

   ```powershell
   .\AIOS.cmd deepseek set
   ```

3. After the launcher verifies `deepseek-flash`, run `.\AIOS.cmd deepseek status`. Look for **本机配置已保存** (saved locally). Setup checks the model list without submitting a chat request.

Windows encrypts the key with DPAPI for your Windows account. Each project path has its own setting. Run `.\AIOS.cmd deepseek set` again to replace the key, switch users or set up a moved checkout. To remove the local copy, shut down the guest and run `.\AIOS.cmd deepseek forget`. Revoke the key on the DeepSeek platform to invalidate it.

#### 3. Boot, check the connection and shut down

1. Double-click **[AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd)** or run `.\AIOS-Linux-Online.cmd` in PowerShell. The first boot creates a separate 64 GiB virtual disk for WeChat that grows as you use it. Use this launcher on subsequent boots. Your build and key are reused.
2. Look for both **网络已连接** (network connected) and **云端开启** (cloud enabled) in the top bar. If only the network is online, check `.\AIOS.cmd deepseek status`. If it says **未保存** (no key saved), shut down, complete step 2 and restart. Orbit and WeChat can connect without a key. If it says **已保存** (saved), check the [connection messages](docs/learning/33-windows-cross.md#一键连接-deepseek-flash) in the launcher terminal.
3. Click the orb at the bottom or press `/`. Type `Give me a calculator with buttons` and press Enter. Press **7 × 6 =** on the keypad and check for **42**. This request may incur charges. DeepSeek can receive your prompt, recent conversation, window summaries and authorized tool results. Press **K** to review sharing.
4. Enter a URL in the top-left address bar and press Enter, or press **F1** to expand Orbit. Press **F7** for the Dock and select the green WeChat icon. Press **F6** for Settings. [WeChat tests cover the QR sign-in screen](docs/learning/51-linux-online.md).
5. Click the power button at the top right of AIOS, confirm shutdown and wait for QEMU to exit. Boot the same architecture and profile to restore content cards. WeChat and AIOS data live on separate disks. Orbit starts with an empty address bar.

| Other ways to start | From the project folder |
| --- | --- |
| Full VM without AI for one session | `.\AIOS.cmd run-linux x86_64 --online --no-deepseek` |
| Full ARM64 VM | Run `.\AIOS.cmd linux-build aarch64`, then open [AIOS-Linux-Online-ARM64.cmd](AIOS-Linux-Online-ARM64.cmd) |
| Canvas and Orbit only | After the x86-64 build, [AIOS-DeepSeek.cmd](AIOS-DeepSeek.cmd) can set up a key and start this profile. Open [AIOS.cmd](AIOS.cmd) with a saved key or [AIOS-Orbit.cmd](AIOS-Orbit.cmd) for manual browsing. [More launch options](docs/learning/33-windows-cross.md) |

#### Start on an Apple Silicon Mac

1. Create a personal key on the [DeepSeek API platform](https://platform.deepseek.com/api_keys). **Upgrading an existing Mac checkout? Set up your external key before pulling.** If you ever committed a key to Git, revoke it and issue a new one. The launcher no longer looks for credentials in the checkout.
2. In Terminal, run the commands below one at a time. Put only your key on the first line. Press **Ctrl+O**, **Enter**, then **Ctrl+X**. If set, `AIOS_KEY_FILE` takes precedence and must point to a file outside the project that you own with mode `0600`.

   ```sh
   mkdir -p "$HOME/.config/aios"
   touch "$HOME/.config/aios/deepseek.key"
   chmod 600 "$HOME/.config/aios/deepseek.key"
   nano "$HOME/.config/aios/deepseek.key"
   ```

3. Follow the [Mac prerequisites](DEVELOPMENT.md#首次构建) for Xcode Command Line Tools, Python and UTM. Run `make setup` at the project root. With the guest shut down, run `make utm`.
4. Run [`./ai.command`](ai.command) and wait for **云端开启** (cloud enabled). Double-click the same file next time. The [daily Mac VM](docs/learning/32-daily-aios.md) uses UTM and Orbit. The online Linux app experiment has been verified on Windows QEMU.

### Try freezing the clock

On Windows x64, install Git and 7-Zip. Check out [dev/windows-cross](https://github.com/tanguoran/AIOS/tree/dev/windows-cross) and open PowerShell at the repository root. The first build downloads dependencies. The demo uses native QEMU with 6 vCPUs and 8 GiB of RAM. No WSL or API key required.

```powershell
.\AIOS.cmd setup
.\AIOS.cmd orbit-build x86_64
.\AIOS.cmd run-cards
```

1. Click the red dot inside **World Time**, at the top left. Its script will stall for 12 seconds.
2. While the clock is stuck, click **Start timer** on the stopwatch and **Pack next item** on the shopping list.
3. Once the clock recovers, click **Change city**. See which dots turned green.

The [isolation test](docs/learning/42-surface-cards.md) in the screenshot runs ten prebuilt examples, each in its own WebView. The disk is temporary. Changes disappear when you quit.

### Build with us

**Which three windows do you open together every day?** [Show us](https://github.com/tanguoran/AIOS/issues/new) what you would keep if you could turn them into a single card. A sketch, a reproducible bug or a translation makes a great first contribution.

Prefer code? [Start with the 7 key](CONTRIBUTING.md#one-key). See how AIOS [validates a binding](src/service_bindings.hpp), handles a click in a [WebKit card](orbit/card_services.cpp) and saves the result in [C++ Core](src/service_records.hpp). We'd also love help testing drag behavior on small screens, improving keyboard access and comparing ARM64 and Mac builds.

[Contributing](CONTRIBUTING.md#english) · [Capability catalog](docs/capabilities.md) · [Agent and MCP](docs/agent-architecture.md) · [Architecture](docs/architecture.md) · [Developer manual](DEVELOPMENT.md) · [Roadmap](docs/roadmap.md)

## 许可证 · License

AIOS 原创代码与文档采用 [MIT 许可证](LICENSE)。第三方代码、字体、[媒体素材](prototype/media/credits.md)及另行下载的软件（含微信）沿用各自的许可。

Original AIOS code and documentation are available under the [MIT License](LICENSE). Third-party code, fonts, [media](prototype/media/credits.md) and separately downloaded software, including WeChat, retain their own licenses.
