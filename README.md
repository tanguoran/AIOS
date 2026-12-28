<p align="center"><strong>English</strong>　·　<a href="README.zh-CN.md">简体中文</a></p>

<h1 align="center">AIOS · Living Canvas</h1>
<p align="center"><strong>The entire computer is a whiteboard.</strong></p>
<p align="center">An experimental Linux operating system where you describe a tool, use it, and change it while it runs.</p>

<p align="center">
  <a href="https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1"><b>Download Preview 1</b></a>　·　
  <a href="#boot-the-desktop">Setup</a>　·　
  <a href="#connect-deepseek">API key</a>　·　
  <a href="docs/showcase/README.md">14 demos</a>　·　
  <a href="CONTRIBUTING.md">Contribute</a>
</p>

[![A handwritten-style postcard, a match-point scoreboard and a live timer change on the AIOS desktop](docs/showcase/en/00-living-canvas-en.gif)](docs/showcase/README.md)

> **“I'm making pour-over coffee. Give me a checklist and a timer.”**
>
> Tick off three steps. Drag the checklist across the board. Ask AIOS to close the card you moved. The timer keeps running. [Watch the 12-second recording →](docs/showcase/en/13-pour-over-en.gif)

The model designs the interface. AIOS owns the data, checks each requested action and handles the clicks. A timer can change color without losing a second. You can lock the model connection and keep using a calculator you just built.

<table>
<tr>
<td width="50%"><a href="docs/showcase/en/01-offline-math-en.gif"><img src="docs/showcase/en/01-offline-math-en.gif" alt="The keypad calculates 42 and keeps working after AI is disconnected"></a><br><strong>Keep the tool.</strong> Disconnect AI and finish the calculation.</td>
<td width="50%"><a href="docs/showcase/en/11-orbit-en.gif"><img src="docs/showcase/en/11-orbit-en.gif" alt="The Orbit browser gets smaller controls while its page stays open"></a><br><strong>Change one part.</strong> Give the current page a slimmer toolbar.</td>
</tr>
</table>

[Interactive recipe](docs/showcase/en/03-cook-along-en.gif)　·　[Two time zones](docs/showcase/en/06-two-cities-en.gif)　·　[One dark mode switch](docs/showcase/en/09-lights-out-en.gif)　·　[Two views of one folder](docs/showcase/en/14-live-folders-en.gif)　·　[All recordings](docs/showcase/README.md)

Real AIOS sessions recorded in QEMU. Clips are edited for clarity and speed. Some tasks took follow-up prompts. Layouts can vary. Download the bilingual [GIFs](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-GIFs-ZH-EN.zip), [MP4s](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-MP4-ZH-EN.zip) or [offline gallery](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-Gallery.html).

## Boot the desktop

**v0.0.7-preview.1** is a pre-release. Pick **one** ZIP. Each contains an installed, writable UEFI disk with Living Canvas, WebView cards, Orbit, My Files and a Wayland terminal. Bring QEMU or UTM. You can start offline without a key, a compiler, WSL or a separate guest installer. Most system labels are currently in Chinese.

| Host | Download | Start after extracting the entire ZIP |
| --- | --- | --- |
| Windows x64 · Intel or AMD | [**x86-64**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip) | Double-click `Start-AIOS.cmd` |
| Apple Silicon Mac | [**ARM64**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip) | Open `AIOS-Preview.utm` with UTM and press Play |

1. Install [QEMU for Windows](https://www.qemu.org/download/#windows) with GTK and UEFI firmware or [UTM for macOS](https://mac.getutm.app/). The supplied profiles use **4 vCPUs and 4 GiB RAM**. Hardware acceleration helps. Windows can also emulate the ARM64 ZIP.
2. Compare the ZIP's SHA-256 with [SHA256SUMS](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/SHA256SUMS). Use `Get-FileHash .\AIOS-v0.0.7-preview.1-x86_64.zip` in PowerShell or `shasum -a 256 AIOS-v0.0.7-preview.1-arm64.zip` in Terminal. Extract into a **new folder** where you can keep the VM.
3. Start the file in the table. If Windows cannot find QEMU, set `AIOS_QEMU_DIR` to the folder containing `qemu-system-x86_64.exe`. In UTM, use the supplied QEMU bundle. Leave its disk inside `Data`.
4. Look for the [address bar and blue orb](docs/learning/evidence/58-desktop.png). Use the top-right power icon to shut down. Wait for the VM to stop, then back up its entire folder. Reopen the **same** VM for your files and content cards. Orbit starts with an empty address bar.

**Manual import** · Create a new Q35 x86-64 or ARM64 `virt` VM. Enable UEFI, disable Secure Boot in that VM, and attach the included `.qcow2` as the first writable **VirtIO Block** disk. Choose VirtIO GPU, RNG, tablet/keyboard and networking. On Mac, use **Show Package Contents → Data** on the `.utm` bundle. One NAT adapter gives Orbit and DeepSeek connectivity. The supplied profiles add separate adapters for Linux apps. [Full settings, file locations and troubleshooting](docs/learning/58-uefi.md)

Both architectures were tested in Windows QEMU. **Apple Silicon UTM import still needs a hardware check.** WeChat and other third-party desktop apps are separate installations. Keep a backup and use test data in this preview.

## Your first minute

| Try | What to look for |
| --- | --- |
| **Ctrl+Alt+T** → `echo hello > hello.txt` → `exit` | Open **F5 → 我的文件** (My Files). The file is in your terminal home directory, `~`. Double-click to preview it. |
| **F1** or the address bar | Orbit opens a single temporary browsing session. Downloads go to `~/下载`. **Shift+click** a download for Save As. **Ctrl+J** shows progress. |
| **F6** / **F7** | Open Settings or the Dock. Drag a card to a grid point. Hover over a card to reveal its close button. |
| **Ctrl+Space** or the **EN** button | Cycle through English, Chinese Pinyin and Japanese romaji. The text clipboard stays inside the VM. Use **Ctrl+Shift+C / V** in Terminal. |

[Open files and supported .deb packages](docs/learning/55-open-apps-terminal.md) · [Folder cards](docs/learning/53-folder-cards.md) · [Keyboard and clipboard](docs/learning/52-input.md)

## Connect DeepSeek

1. Create a personal key on the [DeepSeek API platform](https://platform.deepseek.com/api_keys). Check that your API account has credit. Requests may incur charges.
2. **Inside AIOS**, click **DeepSeek API Key** on the top bar, or press **F6 → DeepSeek API Key**. Type the full key beginning with `sk-` into the first field. The private dialog uses an English keyboard and does not read the host clipboard. **Tab** advances, **Ctrl+A** clears the current field.
3. Enter a separate **12–128 character passphrase** twice. Use printable ASCII letters, numbers, spaces and symbols. Choose **加密保存并启用** (Encrypt and enable). The key is encrypted on this VM's disk. At the next boot, enter the passphrase to unlock or press **Esc** to stay offline.
4. Look for **网络已连接** and **云端开启**. Click the orb or press **/** and try `Give me a calculator with buttons`. Click **7 × 6 =**. The first request checks the connection. Saving or unlocking alone sends no prompt.

<details>
<summary>See the settings, lock the connection or replace a key</summary>

![The private API key dialog with empty key and passphrase fields](docs/learning/evidence/58-new-key.png)

Use **F6 → DeepSeek API Key → 锁定** (Lock) to clear the active key and conversation. To replace a saved key, open the key dialog while locked, select **移除密钥** and confirm **确认移除**. Then enroll a new one. A forgotten passphrase cannot be recovered. Revoke a key at DeepSeek to invalidate it across copies.

Press **K** to review sharing. A request can include your prompt, recent conversation, board summaries and authorized tool results. Passphrase encryption protects the saved key only. Keep used disks and memory snapshots private. [Storage and permissions](docs/learning/58-uefi.md)

</details>

## Build it yourself

The [Windows build kit](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-build-kit.zip) includes the tagged project and both pinned kernel packages. Extract it into a short path such as `D:\AIOS-work` and open PowerShell in its `AIOS` directory. Use Windows x64 with [7-Zip](https://www.7-zip.org/), Internet access and the built-in `curl.exe`, `tar.exe` and `certutil.exe`. Setup downloads the remaining build tools and libraries.

```powershell
.\AIOS.cmd setup
.\AIOS.cmd portable-build all
.\AIOS.cmd portable-test all
.\AIOS.cmd portable-export all
```

Replace `all` with `x86_64` or `aarch64` for a single target. Open the personal VM folder printed by the export command under `out\portable`. Keep the original build disk untouched for tests. [Build and verification notes](docs/learning/58-uefi.md)

<details>
<summary>Windows source checkout and optional Linux app lab</summary>

```powershell
git clone --depth 1 --branch v0.0.7-preview.1 --config core.autocrlf=false https://github.com/tanguoran/AIOS.git
Set-Location AIOS
```

Run the four commands above for the same portable desktop. For the separate developer lab, run `.\AIOS.cmd setup` and `.\AIOS.cmd linux-build x86_64`. The latter downloads the Linux WeChat package. To use the Windows account's encrypted key store in that lab, run `.\AIOS.cmd deepseek set`, enter your key at the hidden prompt and check `.\AIOS.cmd deepseek status`.

Start [AIOS-Linux-Online.cmd](AIOS-Linux-Online.cmd) once. After a normal shutdown, run `.\AIOS.cmd files-init x86_64 --profile linux-online` on a fresh profile and reopen it. The lab has separate disks and [its own launcher](docs/learning/51-linux-online.md). The release ZIP uses the in-guest key dialog.

</details>

<details>
<summary>Start on an Apple Silicon Mac from source</summary>

For the existing [daily Mac developer VM](docs/learning/32-daily-aios.md), follow the [Mac prerequisites](DEVELOPMENT.md#首次构建). Before updating an old checkout, move key setup outside the repository. Revoke any key previously committed. For a new personal file, run the following and enter just the key on one line in the editor.

```sh
mkdir -p "$HOME/.config/aios"
touch "$HOME/.config/aios/deepseek.key"
chmod 600 "$HOME/.config/aios/deepseek.key"
nano "$HOME/.config/aios/deepseek.key"
```

From the project root run `make setup`, shut down the daily VM, then run `make utm` and `./ai.command`. The optional `AIOS_KEY_FILE` override must point to a file outside the repository owned by your account with mode `0600`. The prebuilt `AIOS-Preview.utm` is a separate instance.

</details>

## Help build the next card

[![Ten WebView cards share the canvas. The stopwatch runs while the clock is frozen](docs/learning/evidence/readme-ten-cards.png)](docs/learning/42-surface-cards.md)

**Try breaking one card.** After Windows setup, run `.\AIOS.cmd orbit-build x86_64` and `.\AIOS.cmd run-cards x86_64`. This offline, disposable ten-card experiment uses 6 vCPUs and 8 GiB. Freeze the clock and try the stopwatch and checklist.

| If you like… | Start here |
| --- | --- |
| Designing interactions | [HTML, CSS and SVG cards](docs/html-cards.md) · [Canvas protocol](docs/canvas-protocol-0.3.md) |
| Building OS services | [Architecture](docs/architecture.md) · [Core capability catalog](docs/capabilities.md) · [System objects](docs/system-objects.md) |
| Testing on real hardware | [Report a reproducible issue](https://github.com/tanguoran/AIOS/issues/new) with your architecture, VM version, steps and expected result. Remove private data first. |

Read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a PR. Changes to a registered capability include its documentation and a test. [Development guide](DEVELOPMENT.md) · [Progress log](docs/progress.md)

AIOS project code is [MIT licensed](LICENSE). Bundled software, fonts, dictionaries and media retain their own terms. [Notices](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/THIRD-PARTY-NOTICES.zip) and corresponding sources accompany the [pre-release](https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1).
