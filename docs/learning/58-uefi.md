# 58 · Boot the installed desktop / 导入便携桌面

[Download v0.0.7-preview.1](https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1)　·　[English setup](../../README.md#boot-the-desktop)　·　[中文步骤](../../README.zh-CN.md#启动虚拟机)　·　[SHA-256](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/SHA256SUMS)

This pre-release boots from a single, installed GPT disk. Keep the original ZIP. Extract a fresh copy for every independent machine. After a session, use the power icon to shut down and back up the whole VM before changing its configuration.

这个包开机就能用。系统、内容卡片、文件和加密密钥保存在一块虚拟磁盘上。每台独立虚拟机都从原始 ZIP 新解压一份。换版前请先正常关机并备份整个虚拟机目录。目前没有原地升级程序。请勿把新包解压到旧虚拟机上。

![First boot with an empty Orbit address bar and a DeepSeek API Key button / 首次开机](evidence/58-desktop.png)

## Quick import / 快速导入

| Host / 宿主 | Extract / 解压 | Launch / 启动 |
| --- | --- | --- |
| Windows x64, Intel or AMD | [x86-64 ZIP](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-x86_64.zip) | [QEMU for Windows](https://www.qemu.org/download/#windows) → `Start-AIOS.cmd` |
| Apple Silicon Mac | [ARM64 ZIP](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-arm64.zip) | [UTM](https://mac.getutm.app/) → `AIOS-Preview.utm` → Play |
| Windows x64, ARM emulation | Same ARM64 ZIP | `Start-AIOS.cmd` with `qemu-system-aarch64.exe` |

**Windows.** Install 64-bit QEMU including GTK and edk2. Tested with 11.2.0. Leave the launcher, keyboard module and disk together. For a custom location, set `$env:AIOS_QEMU_DIR = 'D:\Tools\qemu'` in PowerShell, then run `.\Start-AIOS.cmd` in the extracted directory. The x86-64 launcher tries Windows Hypervisor Platform and falls back to software emulation during machine creation. Boot and passphrase processing take longer under emulation. [QEMU accelerators](https://www.qemu.org/docs/master/system/introduction.html)

**Mac.** Move the entire extracted folder to a writable permanent location. Open the supplied bundle in UTM. Keep the QEMU backend with virtualization, UEFI and the bundled disk. The bundle has a new identity independent of the developer's daily AIOS instance. If function keys control macOS, use Fn with the function key or click the toolbar. To create another VM on the same Mac, use the manual import procedure with a separate copy of the disk. [UTM QEMU settings](https://docs.getutm.app/settings-qemu/qemu/) · [Drive interfaces](https://docs.getutm.app/settings-qemu/drive/drive/)

**Windows**　安装包含 GTK、edk2 的 64 位 QEMU，保留完整解压目录。启动器读取环境变量 `AIOS_QEMU_DIR`，也会查找 `Program Files\qemu` 和 PATH。Intel 和 AMD 主机首选 x86-64 版，可使用 WHPX。软件模拟会慢一些。

**Mac**　先把整个解压目录移到可写的长期存放位置，再用 UTM 打开 `AIOS-Preview.utm`。保留 QEMU 后端、硬件虚拟化、UEFI 和随包磁盘。与原有日常开发机分开使用。若 macOS 占用功能键，可同时按 Fn 或点击顶栏。第二台独立实例请用空白镜像副本手动导入，避免同名机器和 UUID 重复。

## Manual UEFI import / 手动导入

1. Create a new VM without an ISO or a direct Linux kernel. In UTM, use a QEMU-based VM. Remove the wizard's **new empty drive** if it precedes the AIOS disk. Leave other VMs untouched.
2. Use a **copy** of the disk below as the first read/write **VirtIO Block** disk. On macOS, right-click the `.utm` bundle and use **Show Package Contents**. Use **Import** in UTM's Drives pane.
3. Apply the device settings in the table. Boot and check for the address bar. If EFI stops in a shell, try `exit` and choose the VirtIO disk in Boot Manager. Do not initialize or format the disk.

新建空虚拟机，跳过 ISO 和宿主直载内核。将下表中的文件**复制**出来再导入。Mac 右键 `.utm` → 显示包内容 → `Data`。磁盘接口选 VirtIO，排在第一位，可读写。若向导自动建了新空盘，确保它不占第一块盘的位置。遇到 EFI Shell 可输入 `exit`，在启动管理器中选 VirtIO 磁盘。请勿初始化或格式化 AIOS 磁盘。

| Item / 项目 | Required profile / 配置 |
| --- | --- |
| x86-64 | Q35 · `AIOS-x86_64.qcow2` · UEFI `EFI/BOOT/BOOTX64.EFI` |
| ARM64 | `virt` · `AIOS-Preview.utm/Data/AIOS-arm64.qcow2` · UEFI `EFI/BOOT/BOOTAA64.EFI` |
| Firmware / 固件 | UEFI with a fresh variable store, Secure Boot **off in this VM only**. 使用独立空白变量文件，只关闭虚拟机内的安全启动。 |
| Compute / 资源 | 4 vCPUs · 4096 MiB RAM · VirtIO RNG |
| Storage / 存储 | QCOW2 · VirtIO Block · 512-byte logical sectors · `/dev/vda` · 18.03 GiB virtual capacity, allocated as written |
| Display / 显示 | VirtIO GPU, 2D, 1440 × 900 · Scale to fit / 按窗口缩放 |
| Input / 输入 | VirtIO keyboard and tablet, or USB 3 controller with USB keyboard and **absolute tablet** / 绝对定位指针 |
| Network / 网络 | First VirtIO NIC on DHCP/NAT or UTM Shared. No port forwards. 第一张网卡用于 Orbit 与云端。 |
| Audio / 音频 | VirtIO sound, playback only. Optional for manual import. 仅输出。 |

A single NIC is sufficient for browsing and model access. Without the extra app adapters, Terminal and installed apps start offline. Use the supplied profiles for their separate outbound access. See [the hardware description](../../tools/cross/portable_profile.py) for the seven additional adapters. The disk requires the virtual devices above. VMware, VirtualBox, bare metal and other untested targets have no compatibility claim in this preview.

手动导入只配一张网卡时，终端和自行安装的应用离线运行，Orbit 和 DeepSeek 可用主网卡。随包配置为终端和六个应用槽分别提供独立网卡。物理机、VMware、VirtualBox 等设备组合未经验证。`.qcow2` 是虚拟硬盘，转换文件格式后仍需匹配上表中的设备。

## Key enrollment / 密钥与口令

[Create your own DeepSeek API key](https://platform.deepseek.com/api_keys). From **F6 → DeepSeek API Key** or the top bar, type the full key, then a separate 12–128 printable ASCII passphrase twice. Use the English layout. **Tab** moves between fields, **Ctrl+A** clears one field, **Esc** cancels. Select **加密保存并启用**. At the next boot, enter only your passphrase. The first prompt you choose to submit contacts the provider and may cost money. Review sharing with **K**.

[创建自己的 API Key](https://platform.deepseek.com/api_keys)，在顶栏或 **F6 → DeepSeek API Key** 输入。使用英文键盘，手动输入完整密钥，再输入两次单独的口令。口令长度为 12 到 128 个可打印的 ASCII 字符。选 **加密保存并启用**。下次开机可以只输入口令解锁，也可以取消并离线使用。保存不会将问题发给模型。

| [F6 → Settings / 系统设置](evidence/58-settings.png) | [Enter a key / 首次设置](evidence/58-new-key.png) | [Unlock / 开机解锁](evidence/58-unlock.png) |
| --- | --- | --- |
| ![Settings](evidence/58-settings.png) | ![Empty fields](evidence/58-new-key.png) | ![Unlock prompt](evidence/58-unlock.png) |

**Lock and replace.** Choose **锁定** to clear the active key and conversation. While locked, click **移除密钥** and **确认移除** to forget the local record. A forgotten passphrase cannot be recovered. Replace the local record with a new key and revoke the old one at the provider. Copies of disks and snapshots may retain earlier data. Avoid live memory snapshots and untrusted VM images.

**锁定与更换。** 在 F6 中点 **锁定** 结束会话。锁定状态下可点 **移除密钥 → 确认移除**，然后重新设置。口令无法找回。清除本地记录不会撤销服务商处的密钥，备份和快照也可能留有旧记录。请妥善保管用过的虚拟磁盘和内存快照。

## Try the installed tools / 验证桌面

1. Press **F1**. [Orbit shows its controls](evidence/58-orbit.png). A new session begins with an empty address bar. **Ctrl+J** opens downloads. 重新启动后不恢复浏览会话。
2. Press **Ctrl+Alt+T**. In [Terminal](evidence/58-terminal.png), run `echo ready > welcome.txt` followed by `exit`. Go to **F5 → 我的文件**. [The same file is visible in the home folder](evidence/58-files.png). 终端的 `cd ~` 和「我的文件」进入同一目录。
3. Leave that folder open, use the power icon and restart. [The folder and file return](evidence/58-restored.png). Settings and browsing sessions stay closed. 关机前保留内容卡片，下次离线重建。
4. With your own key unlocked, click the orb and ask `Give me a calculator with buttons`. Tap `7 × 6 =`. Lock the connection and keep calculating. 输入具体任务即可，生成的样式可以不同。

## Implementation / 实现与边界

- [Windows 构建器](../../tools/cross/portable.py)把独立内核、initramfs 和本项目的[微型 UEFI 入口](../../board/virt/boot.zig)写进 [FAT32 ESP 和 GPT](../../tools/cross/uefi_disk.py)。固件从默认路径加载入口，入口只启动同卷上的 `\LINUX.EFI`，用 `initrd=\INITRD` 传递内存根。保留 ARM64 的 EFI 包装。[Linux EFI stub](https://docs.kernel.org/admin-guide/efi-stub.html)
- [启动检查](../../src/file_volume.cpp)按分区号、用途、读写属性、ext4 标签和文件卷身份校验。`vda1` 为 128 MiB EFI 分区，`vda2` 为 32 MiB Core 对象盘，`vda3` 为 1 GiB Orbit Web 运行卷，`vda4` 为 896 MiB Linux 应用运行卷，`vda5` 为 16 GiB 文件卷。启动期把 1、3、4 设为只读。缺盘或不匹配时终止挂载，禁止另选其他盘格式化。
- [可信键盘面板](../../src/key_dialog.hpp) → [本机密钥服务](../../src/local_key.cpp) → [会话后端](../../src/conversation.cpp)。目录模式 `0700`，记录模式 `0600`，文件位于 `/data/credentials-1000/deepseek.v1`。使用 [OpenSSL scrypt](https://docs.openssl.org/3.5/man7/EVP_KDF-SCRYPT/) 派生 32 字节密钥，固定 N=131072、r=8、p=1，随机 16 字节盐和 12 字节 nonce。AES-256-GCM 验证头部与等长密文，写入后以禁止覆盖方式原子发布。口令不落盘。加密范围仅限保存的密钥，文件和个人对象未做整盘加密。
- 发行镜像在虚拟机内设置凭据，仅用于默认 `https://api.deepseek.com` 和 `deepseek-flash`。不从宿主导入密钥，不向模型提供口令或密钥操作工具。[本机能力和验证](../capabilities.md#仅限本人操作的-deepseek-密钥)与[开发机密钥通道](33-windows-cross.md)分别记录。
- Windows 的 QEMU 模块只作用于自己的 GTK 窗口。UTM 的[固件参数](https://github.com/utmapp/UTM/blob/main/Configuration/UTMQemuConfiguration%2BArguments.swift)使用独立的只读固件和可写变量存储。发布包内只有从固定工具包校验出的全新变量模板。USB 键盘可能比传统 PS/2 设备出现得晚，来宾在降权前等候绝对定位设备和实际键盘，避免错过输入节点。

## Rebuild and verify / 构建与验收

On Windows x64, install 7-Zip. Extract the [build kit](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/AIOS-v0.0.7-preview.1-build-kit.zip) and run from its `AIOS` directory. Keep the included `.cache` directory. The kit contains the two kernel packages removed from the live Alpine mirror. Other tools, libraries and source inputs are downloaded and checked against the project locks. The same commands work in a fresh Git checkout. No existing guest, WebView session or host API key is required.

```powershell
.\AIOS.cmd setup
.\AIOS.cmd portable-build all
.\AIOS.cmd portable-test all
.\AIOS.cmd portable-export all
```

`out/portable` contains factory disks addressed by their hash. The export action copies each into a separate writable folder with its launcher and preserves existing exports. Rebuilding generates fresh partition identities. Verify the published ZIP against the published hash and compare independent builds by contents and behavior.

开发者可将 `all` 改为 `x86_64` 或 `aarch64`。只在导出的个人目录中使用可写虚拟机。保持原始构建盘不变。不同构建会重新生成分区标识与文件卷配对身份，因此独立构建的磁盘摘要会变化。

| Check / 验收 | Scope / 范围 |
| --- | --- |
| [Firmware boot](../../tools/cross/portable_test.py) | One disk, no `-kernel`, `-initrd` or `-append`. Four QEMU boots per profile with disposable overlays. Test top bar, F6, synthetic key, no prompt, wrong and correct passphrase, lock, explicit removal, Orbit, terminal and restored file. Check for plaintext in the test overlay and logs. |
| [ZIP boot](../../tools/cross/portable_package_test.py) | Extract to a new directory with spaces, verify every member, run the packaged Windows launcher with headless screen and audio plus a private test console, check the services and shut down normally. |
| [Capability checks](../../tools/test-capability-guide.py) | `.\AIOS.cmd test-capabilities`. Developer guests also use `.\AIOS.cmd test-services all --mode WA` and `.\AIOS.cmd test-mcp all` with mock inference. |
| Hardware limits / 验收边界 | Windows QEMU, x86-64 and ARM64. The additional ARM64 test exercises USB input and a two-device pflash configuration. Mac UTM, Apple hardware acceleration and an actual billed provider request are separate tests. |

Optional additional boot profiles after the build / 构建后可追加测试

```powershell
$python = ".\.cache\win\python\python.exe"
& $python -B -X utf8 tools/cross/portable_test.py x86_64 --apps --accelerate
& $python -B -X utf8 tools/cross/portable_test.py x86_64 --usb
& $python -B -X utf8 tools/cross/portable_test.py aarch64 --apps --usb
```

### Release engineering / 维护者打包

The [pre-release](https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1) provides the tagged build kit, [Alpine and Core sources](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/Source-Alpine-and-Core.zip), Debian source sets [01](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/Source-Debian-01.zip), [02](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/Source-Debian-02.zip), [03](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/Source-Debian-03.zip), [04](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/Source-Debian-04.zip), and [third-party notices](https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/THIRD-PARTY-NOTICES.zip). Extract the Debian sets into one folder. For each source version use the matching `.dsc` and its adjacent archives. Alpine source directories include the release's aports revision, APKBUILD, configuration and patches. The VM ZIPs include the notices and an internal checksum list.

For a modified component, use its supplied sources and package recipe, rebuild the appropriate architecture, then update that package's checksum and location in the corresponding [Debian runtime locks](../../tools/cross/orbit_deps.py), [Alpine lock](../../tools/cross/packages.json) or [tool inputs](../../tools/cross/setup.py). Use an isolated checkout with the rebuilt package in its cache. Rebuild the disk with `portable-build` and export a new VM. The EFI entry point requires no signing key. The distribution helpers check the original release inputs and are specific to this version.

维护者从已审核的干净提交打包。源码包、声明和双语演示需单独准备。下列命令只在本地生成和验证文件，不会自动发布。`out/AIOS-Showcase` 用已经核对过的合成测试实录，禁止改用个人工作区或使用过的磁盘。

```powershell
$python = ".\.cache\win\python\python.exe"
& $python -B -X utf8 tools/cross/portable_sources.py debian
& $python -B -X utf8 tools/cross/portable_sources.py alpine
& $python -B -X utf8 tools/cross/portable_sources.py bundle
& $python -B -X utf8 tools/cross/portable_release.py images
& $python -B -X utf8 tools/cross/portable_package_test.py all
& $python -B -X utf8 tools/cross/portable_release.py demos
& $python -B -X utf8 tools/cross/portable_release.py kit
& $python -B -X utf8 tools/cross/portable_release.py checksums
& $python -B -X utf8 tools/cross/portable_release.py verify
```

The shareable set is listed in `out/preview/SHA256SUMS`. Publish only the named files plus that manifest. Do not use a recursive ZIP of a build or VM directory.
