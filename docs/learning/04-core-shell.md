# 04 从一行串口命令跟进 AIOS Core

本节以 Linux 6.18.7、BusyBox 1.37.0 和 ARM64 QEMU virt 为例。先看 [启动配置](../../board/virt/overlay/etc/inittab)，再跟踪 [Shell](../../src/shell.cpp)、[IPC 服务](../../src/server.cpp) 和 [Core](../../src/core.cpp)。

## 谁在等输入

Buildroot 的 `fs/cpio/init` 挂载 devtmpfs，尝试把文件描述符 0、1、2 重新接到 `/dev/console`，最后用 `exec /sbin/init` 替换自身，PID 保持为 1。BusyBox init 读取 `/etc/inittab`，完成 `sysinit` 后执行以下配置。

```text
::respawn:/usr/bin/aios-core --guest
::respawn:/usr/bin/aios-shell --guest
```

BusyBox 源码 `init/init.c` 的 `init_main` 通过 `run_actions` 调用 `run`。它为子进程建立会话、准备标准流，最后由 `init_exec` 运行目标程序。进程退出以后，PID 1 回收它并重新拉起。

v0.0.1 中，Shell 通过同进程 C++ 调用访问 Core。v0.0.2 中，[Core 入口](../../src/main.cpp) 以 root 身份启动本地服务，等待 Unix 套接字请求。Shell 降至 UID/GID 1000 后独立读取串口。`version` 能立即返回本地版本。`status` 需要等待 Core 应答，可以用来检查两个进程是否已经连通。

## 从 PL011 接收 FIFO 到 status

以下是非 DMA 接收路径。串口中断和进程读取是两个独立执行上下文，中间由缓冲区衔接。

1. QEMU 将输入交给 PL011。内核 `drivers/tty/serial/amba-pl011.c` 的 `pl011_int` 处理接收中断，经过 `pl011_rx_chars`、`pl011_fifo_to_tty` 取出 FIFO 中的字节并交给 TTY。随后 `tty_flip_buffer_push` 提交缓冲数据。
2. 默认 N_TTY 行规程在规范模式下处理回显和行编辑。按回车后，完整一行可供进程读取。跟踪 `fs/read_write.c` 的 `read`、`drivers/tty/tty_io.c` 的 `tty_read` 和 `drivers/tty/n_tty.c` 的 `n_tty_read`。
3. `Shell::run` 用 `poll` 等待控制台和已连接的套接字，用 `read` 从文件描述符 0 读取输入。命令行最多 293 字节，超长时丢弃整行。收到换行后，`Shell::dispatch` 用 `trim` 去除两端空白，再按白名单匹配命令。`std::string_view` 引用当前行，只在本次同步调用期间有效。字符不会交给系统命令解释器执行。
4. `Shell::call` 首次连接 `/run/aios.sock` 后，发送带请求编号的 `system.status`。服务端将已验证的连接身份传入 `Core::dispatch`。应答中的 `pid` 是 Core PID，`uid` 是请求者 UID。还会给出同 UID 的订阅数和对象存储状态。详细帧格式见 [06 本地 IPC](06-ipc.md)。
5. 收到匹配的成功应答后，Shell 调用本地 `uname()` 和 `getpid()`。Linux 的 `uname()` 对应 `kernel/sys.c` 的 `SYSCALL_DEFINE1(newuname, ...)`，将系统名、内核发行版本和机器架构等字段复制给用户空间。这里显示的内核版本和 `version` 输出的 AIOS 版本来源不同。
6. `printf` 和 `puts` 经 libc 向标准输出写入数据。沿 `write`、`tty_write`、`n_tty_write` 跟踪到串口发送路径。提示符末尾没有换行，Shell 在等待下一行前显式执行 `fflush(stdout)`。否则即使用户进程已经开始等输入，提示符也可能仍留在用户空间缓冲区。

`uptime` 用 `clock_gettime(CLOCK_BOOTTIME)` 获取自启动以来的秒数，包括挂起时间。Linux 可通过 vDSO 完成时钟查询。走系统调用时可查看 `kernel/time/posix-timers.c` 的 `posix_get_boottime_timespec` 或裁剪 POSIX 定时器后的 `kernel/time/posix-stubs.c`。清屏和重启 Core 都不会将这一时钟归零。

## 从 poweroff 到虚拟机关机

Shell 请求 `system.poweroff` 或 `system.reboot`。Core 核对运行模式、调用者身份和自身启动环境。来宾中的 `started_by_init` 要求有效 UID 为 0、父进程号为 1，并核对 `/proc/1/exe` 与 `/bin/busybox` 的设备号和 inode。该检查依赖受信任的目标镜像与启动配置，不能独自证明当前环境是虚拟机。宿主模式始终拒绝这两个请求。

1. 服务端 `flush` 把完整成功应答送入内核套接字缓冲区，随后由 `Core::signal_init` 通过 `kill(1, SIGUSR2)` 请求关机，通过 `kill(1, SIGTERM)` 请求重启。信号由 `kernel/signal.c` 中的 `kill` 系统调用递送。Shell 打印确认后暂停处理输入，若 6 秒后仍未终止则恢复控制台。
2. BusyBox 的 `halt_reboot_pwoff` 调用 `run_shutdown_and_kill_processes`，执行 [数据卷关机脚本](../../board/virt/overlay/etc/aios-data)、终止其他进程并同步数据，再通过 `pause_and_low_level_reboot` 触发 `reboot` 系统调用。这两个信号的约定属于 BusyBox init。更换 PID 1 实现时需重新检查。
3. 关机路径可从 `kernel/reboot.c` 的 `kernel_power_off` 跟到 `arch/arm64/kernel/process.c` 的 `machine_power_off`。在采用 PSCI 的 virt 平台，`drivers/firmware/psci/psci.c` 的 `psci_sys_poweroff` 发出 `SYSTEM_OFF`。看到 `Powering off...` 表示 Core 已接受请求，验收还需要确认虚拟机实际退出。

## 实验与排障

在项目根目录运行宿主测试，覆盖命令解析、进程间通信、订阅、[对象存储](07-objects.md) 和电源拒绝路径。macOS 使用 `CLOCK_MONOTONIC`，`status` 会显示 Darwin。

```sh
make test-host
```

再通过 `make run` 启动目标。依次输入 `version`、`status`、`uptime`、`clear`，几秒后再次输入 `uptime`。检查 Linux 架构为 `aarch64`，清屏后时间继续增长。输入 `version; ls` 应被拒绝，下一条 `help` 仍可执行。最后用 `poweroff` 关机。

- 有内核日志但没有欢迎语时，检查 initramfs 内 `/usr/bin/aios-shell` 是否存在且可执行，并按 [01 构建与 ELF](01-buildroot.md) 核对架构与链接方式。本版为静态链接。若未来改成动态链接，解释器缺失也能导致 `execve` 返回 `ENOENT`。
- 若本地命令正常而 `status` 失败，检查 `/usr/bin/aios-core`、`/proc` 和套接字权限。按 [08 Shell 事件](08-shell-events.md) 的双客户端实验，将 IPC 故障与串口输入故障分开定位。
- 有提示符但收不到按键时，确认 QEMU 串口连接到当前终端，检查内核参数 `console=ttyAMA0` 和 `CONFIG_SERIAL_AMBA_PL011_CONSOLE`。用带符号的 `vmlinux` 调试时，可在 `pl011_rx_chars` 和 `n_tty_read` 分别设断点，区分接收中断和进程读路径。
- 电源操作被拒绝时，先检查启动参数、`/proc` 挂载和 PID 1 的可执行文件。若已经显示关机请求但虚拟机未退出，可在 `kernel_power_off` 与 `psci_sys_poweroff` 设断点，确认请求走到了哪一步。
