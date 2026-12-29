<p align="center"><strong>English</strong>　·　<a href="README.zh-CN.md">简体中文</a></p>

<h1 align="center">AIOS · Living Canvas</h1>
<p align="center"><strong>The entire computer is a whiteboard.</strong></p>
<p align="center">An experimental Linux operating system where you describe a tool, use it, and change it while it runs.</p>

<p align="center">
  <a href="https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip"><strong>↓ Download for Windows · x86-64 ZIP · 555 MiB</strong></a><br>
  <a href="https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip"><strong>↓ Download for Apple Silicon · ARM64 ZIP · 535 MiB</strong></a>
</p>

<p align="center">
  <a href="https://github.com/tanguoran/AIOS/releases/latest">Latest release</a>　·　
  <a href="#boot-the-desktop">Setup</a>　·　
  <a href="#connect-deepseek">API key</a>　·　
  <a href="#14-live-demos">14 demos</a>　·　
  <a href="CONTRIBUTING.md">Contribute</a>
</p>

[![Four prompts build a Kyoto postcard, a packing list and a clock. Camera and film stay checked when the digits move below the moon.](docs/showcase/en/00-living-canvas-en.gif)](docs/showcase/en/00-living-canvas-en.gif)

**Four prompts, one trip to Kyoto.** Start with a postcard you can write on. Add a packing list and a clock. The moon gets in the way, so ask AIOS to move the digits down a little. The clock keeps ticking. Camera and film stay checked.

[Read all four prompts](docs/showcase/README.md#00-京都行前白板-packing-for-kyoto) · [Watch 14 more demos ↓](#14-live-demos)

## Boot the desktop

Choose **one** ZIP for **v0.0.7-preview.1**. Each contains an installed, writable UEFI disk with Living Canvas, WebView cards, Orbit, My Files and a Wayland terminal. Bring QEMU or UTM. You can start offline without a key, a compiler, WSL or a separate guest installer. Most system labels are currently in Chinese.

| Host | Download | Start after extracting the entire ZIP |
| --- | --- | --- |
| Windows x64 · Intel or AMD | [**x86-64**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip) | Double-click `Start-AIOS.cmd` |
| Apple Silicon Mac | [**ARM64**](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip) | Open `AIOS-Preview.utm` with UTM and press Play |

1. Install [QEMU for Windows](https://www.qemu.org/download/#windows) with GTK and UEFI firmware or [UTM for macOS](https://mac.getutm.app/). The supplied profiles use **4 vCPUs and 4 GiB RAM**. Hardware acceleration helps. Windows can also emulate the ARM64 ZIP.
2. Compare the ZIP's SHA-256 with [SHA256SUMS](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/SHA256SUMS). Use `Get-FileHash .\AIOS-v0.0.7-preview.1-x86_64.zip` in PowerShell or `shasum -a 256 AIOS-v0.0.7-preview.1-arm64.zip` in Terminal. Extract into a **new folder** where you can keep the VM.
3. Start the file in the table. If Windows cannot find QEMU, set `AIOS_QEMU_DIR` to the folder containing `qemu-system-x86_64.exe`. In UTM, use the supplied QEMU bundle. Leave its disk inside `Data`.
4. Look for the [address bar and blue orb](docs/learning/evidence/58-desktop.png). Use the top-right power icon to shut down. Wait for the VM to stop, then back up its entire folder. Reopen the **same** VM for your files and content cards. Orbit starts with an empty address bar.

**Manual import** · Create a new Q35 x86-64 or ARM64 `virt` VM. Enable UEFI, disable Secure Boot in that VM, and attach the included `.qcow2` as the first writable **VirtIO Block** disk. Choose VirtIO GPU, RNG, tablet/keyboard and networking. On Mac, use **Show Package Contents → Data** on the `.utm` bundle. One NAT adapter gives Orbit and DeepSeek connectivity. The supplied profiles add separate adapters for Linux apps. [Full settings, file locations and troubleshooting](docs/learning/58-uefi.md)

Both architectures were tested in Windows QEMU. **Apple Silicon UTM import still needs a hardware check.** WeChat and other third-party desktop apps are separate installations. Keep backups and try the system with test data first.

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

### New on the development branch

Build from the current source to try these controls. The preview downloads above still contain the original release.

| Goal | What to do |
| --- | --- |
| Arrange the desktop | Click **整理** or press `F8` to balance the board. Use `Ctrl+F8` to pick columns, rows or a main window. Turn off **自适应大小** to keep current sizes for that arrangement. Undo with `Shift+F8`. [How it works](docs/learning/60-arrange.md) (Chinese). |
| Give a window more room | Try “Arrange the desktop with Orbit on the right at 60%.” Expand Orbit first. Its compact address bar stays where you left it. |
| Ask by voice | Hold the orb for about half a second and release when listening starts. Pause for a second after speaking. AIOS sends the recording to DeepSeek, then submits the transcript. Press Esc to cancel. |
| Check a source | With cloud access enabled, try “Find the official Python downloads page and cite the source.” Open the answer card and select a source to copy its link. |
| Ask about a file | Choose `+` in the composer, or select a file in My Files and choose Ask AI. Check its name before submitting. This sends the entire attachment to the cloud. |
| Listen to the answer | Ekho reads Mandarin and eSpeak NG reads English and Japanese inside the guest. Stop the current reading at any time. Use `F6` to turn web search and read-aloud on or off independently. |

All four card edges snap to the grid. The number of whole cells varies by resolution. See [geometry, file types and privacy](docs/learning/59-grid-and-media.md) (Chinese).

## 14 live demos

Watch a request being typed, sent to DeepSeek and put to use on the full AIOS desktop. Captions summarize the prompts. Long waits are cut and some actions are sped up. Select a GIF for full size or open the bilingual gallery for the original prompts.

The recordings on this page are new. The GIF, MP4 and offline gallery downloads below keep the original release edits.

[Bilingual gallery](docs/showcase/README.md) · [Download GIFs](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-GIFs-ZH-EN.zip) · [MP4s](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-MP4-ZH-EN.zip) · [Offline gallery](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-Gallery.html)

[Coffee](#one-pour-over-and-two-tools) · [Focus timer](#redesign-a-running-timer) · [Recipe](#a-recipe-that-remembers) · [Postcard](#write-on-a-kyoto-postcard) · [Folders](#five-minutes-to-pick-favorites)<br>
[Scoreboard](#play-the-deciding-point) · [Calculator](#do-the-math-offline) · [Stopwatch](#which-lap-was-faster) · [World clocks](#make-room-for-the-seconds) · [Orbits](#an-orbit-inside-an-orbit) · [Breathing orb](#six-seconds-under-the-stars)<br>
[Dark mode](#just-the-dark-mode-switch) · [Dock](#a-dock-in-two-columns) · [Orbit](#a-slimmer-toolbar-for-orbit)

### One pour-over and two tools

“Give me a pour-over checklist and a three-minute timer.” Check off three steps and drag the list down. Then ask, “Close only the list I moved.”

[![A coffee checklist moves and closes while the three-minute timer keeps running](docs/showcase/en/13-pour-over-en.gif)](docs/showcase/en/13-pour-over-en.gif)

### Redesign a running timer

“Make the ring gold on indigo. Keep counting.” The timer even counts the time spent waiting for the redesign.

[![A running focus timer changes from mint to indigo and gold without restarting](docs/showcase/en/02-live-redesign-en.gif)](docs/showcase/en/02-live-redesign-en.gif)

### A recipe that remembers

“Give me a four-step recipe for twice-cooked pork in Chinese.” Tick every box, close the card and press **F3**. All four checks are still there.

[![All four cooking steps stay checked when the recipe reopens](docs/showcase/en/03-cook-along-en.gif)](docs/showcase/en/03-cook-along-en.gif)

### Write on a Kyoto postcard

“Draw a Kyoto sunset with room for a note.” Type a meeting time and a reminder to bring film. Close the postcard and press **F3**.

[![A note becomes a writable Kyoto postcard and keeps its message when reopened](docs/showcase/en/07-kyoto-postcard-en.gif)](docs/showcase/en/07-kyoto-postcard-en.gif)

### Five minutes to pick favorites

“Put a five-minute timer below these two folder views.” Disconnect the model. Star the portrait notes on the left and watch Favorites go from three files to four.

[![A five-minute timer appears under two folder views. Starring the portrait notes changes the count from three to four.](docs/showcase/en/14-live-folders-en.gif)](docs/showcase/en/14-live-folders-en.gif)

### Play the deciding point

“Make a ping-pong scoreboard starting at 9–9.” Mint and Coral trade points to 11–11. Two taps settle the match.

[![A table tennis scoreboard goes from 9–9 to 13–11](docs/showcase/en/04-match-point-en.gif)](docs/showcase/en/04-match-point-en.gif)

### Do the math offline

“Make a navy calculator with orange keys.” Disconnect the model, tap **7 × 6 =**, then **+ 8 =**.

[![The calculator works offline and adds 8 to the result of 7 × 6](docs/showcase/en/01-offline-math-en.gif)](docs/showcase/en/01-offline-math-en.gif)

### Which lap was faster

“Build a black-and-yellow stopwatch that remembers two laps.” Compare **4.443 s** with **5.468 s**, then reset it.

[![A stopwatch compares laps of 4.443 and 5.468 seconds](docs/showcase/en/08-lap-timer-en.gif)](docs/showcase/en/08-lap-timer-en.gif)

### Make room for the seconds

“Show Tokyo and London with live seconds.” The seconds wrap. Ask for smaller digits, then watch both clocks tick offline.

[![A second prompt fits the digits on a single line. Tokyo and London keep ticking offline.](docs/showcase/en/06-two-cities-en.gif)](docs/showcase/en/06-two-cities-en.gif)

### An orbit inside an orbit

“Show me how the Sun, Earth and Moon move.” Follow the blue Earth, then the white Moon. The animation simplifies distance and speed.

[![The Moon orbits Earth as Earth moves around the Sun](docs/showcase/en/05-two-orbits-en.gif)](docs/showcase/en/05-two-orbits-en.gif)

### Six seconds under the stars

“Draw a turquoise breathing orb.” Add fine gold rings and a few stars. Breathe along for the last six seconds, shown at real speed.

[![A breathing orb expands for three seconds and contracts for three seconds](docs/showcase/en/12-starry-breath-en.gif)](docs/showcase/en/12-starry-breath-en.gif)

### Just the dark mode switch

“Give me just the dark mode switch.” Try it, then press **F6**. The full Settings panel shows the same state.

[![One switch changes the same dark mode setting shown in the full system panel](docs/showcase/en/09-lights-out-en.gif)](docs/showcase/en/09-lights-out-en.gif)

### A dock in two columns

“Put my apps in two columns with purple accents.” Open Settings, then launch Orbit from the same dock.

[![The two-column purple dock launches Settings and Orbit](docs/showcase/en/10-app-dock-en.gif)](docs/showcase/en/10-app-dock-en.gif)

### A slimmer toolbar for Orbit

“Switch Orbit to its reading layout.” The start page stays open. Type an address, then close without navigating. A blank address bar remains.

[![Orbit switches to a slim toolbar on its start page. Closing the window clears the unsubmitted address.](docs/showcase/en/11-orbit-en.gif)](docs/showcase/en/11-orbit-en.gif)

[Start AIOS](#boot-the-desktop) · [Build it yourself](#build-it-yourself)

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

AIOS project code is [MIT licensed](LICENSE). Bundled software, fonts, dictionaries and media retain their own terms. [Notices](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/THIRD-PARTY-NOTICES.zip) and corresponding sources accompany the [release](https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1).
