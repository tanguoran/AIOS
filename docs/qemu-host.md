# Apple Silicon 上的 QEMU

Linux 构建环境负责编译。目标虚拟机直接运行在 macOS 上，使用 Apple 的 Hypervisor.framework（HVF）加速 ARM64 指令。这样可以单独启动、关机和调试 AIOS。

## 准备命令行入口

在仓库根目录运行 `tools/setup-qemu.sh`。脚本优先使用 `PATH` 中的 `qemu-system-aarch64`，在项目里创建符号链接。如果找不到该命令，脚本使用 Xcode 的 `cc` 编译一个很小的 C 入口，动态链接已有的 UTM 框架。两种路径都生成 `.cache/qemu/bin/qemu-system-aarch64`。

默认查找 `/Applications/UTM.app`。如安装位置不同，可指定绝对路径，例如 `UTM_APP="$HOME/Applications/UTM.app" tools/setup-qemu.sh`。不需要启动 UTM 图形界面、创建 UTM 配置或挂载磁盘。

本机验证基线为 M2 Max、macOS 27.2.1、UTM 5.0.9、QEMU 10.0.12。UTM 提供的 `qemu-aarch64-softmmu.framework/qemu-aarch64-softmmu` 通用二进制 SHA-256 为 `e8548dec54d4bd9036fb90c6900aeec73adc581a614abb89fc22e84aab599634`。需要对照版本时执行以下命令。

```sh
.cache/qemu/bin/qemu-system-aarch64 --version
.cache/qemu/bin/qemu-system-aarch64 -accel help
shasum -a 256 /Applications/UTM.app/Contents/Frameworks/qemu-aarch64-softmmu.framework/qemu-aarch64-softmmu
```

## 入口与诊断

入口依次调用 `qemu_init`、`qemu_main_loop`、`qemu_cleanup`。函数声明可对照 [QEMU 10 的头文件](https://github.com/qemu/qemu/blob/v10.0.0/include/system/system.h#L101-L103)。该入口只为无图形串口实验设计，依赖 UTM 导出的内部接口。UTM 移动或升级后需要重新运行脚本。如果链接时提示符号不存在，使用独立安装的 QEMU 并重新配置。

脚本只为新生成的本地入口执行临时签名并声明 `com.apple.security.hypervisor` 权限，UTM 文件保持原样。若 HVF 初始化失败，可用 `sysctl kern.hv_support` 检查主机支持，并用 `codesign --display --entitlements - .cache/qemu/bin/qemu-system-aarch64` 检查入口权限。

脚本以 `-S` 暂停虚拟 CPU，通过 QEMU Monitor Protocol（QMP）请求状态，再发送 `quit`。日志位于 `.cache/qemu/preflight.log`，出现 `prelaunch` 表示已成功创建暂停的 HVF 虚拟机。此时没有执行 Linux 指令，启动和交互仍需通过 `make test` 验证。
