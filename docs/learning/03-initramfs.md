# 03 从 initramfs 到 BusyBox init

## 观察根文件系统

`Image` 是 ARM64 内核，`rootfs.cpio.gz` 是 gzip 压缩的 newc 归档。QEMU 的 `-initrd` 选项把归档放进来宾内存，Linux 将它解包到根目录。v0.0.1 的所有运行期写入随内存一起消失。v0.0.2 在保留内存根目录的同时，为持久化对象单独挂载 ext4 卷。

在项目根目录执行下列命令，读取构建产物，核对入口脚本和两个进程的可执行文件。

```sh
cd out/images
shasum -a 256 -c SHA256SUMS
grep -E '^(init|dev/console|bin/busybox|bin/sh|sbin/init|etc/inittab|etc/aios-data|usr/bin/aios-(core|shell))$' rootfs.list
gzip -dc rootfs.cpio.gz | cpio -itv 2>/dev/null | grep -E ' (init|dev/console|sbin/init|bin/sh|etc/aios-data|usr/bin/aios-(core|shell))( |$)'
cd ../..
```

Buildroot 的 `fs/cpio/cpio.mk` 安装 `/init`，在 fakeroot 环境中准备字符设备 `/dev/console`，主设备号 5、次设备号 1。归档里要提前有这个节点，因为用户空间还没机会挂载 devtmpfs。内核会在执行第一个程序前打开控制台。

## 逐层跟踪控制流

| 位置 | 要观察的行为 |
| --- | --- |
| Linux 6.18.7 `init/initramfs.c` | `rootfs_initcall(populate_rootfs)` 调度解包，`do_populate_rootfs` 调用 `unpack_to_rootfs`，创建目录、普通文件、设备节点和链接 |
| Linux `init/main.c` | `wait_for_initramfs` 等待解包完成，`console_on_rootfs` 连接标准流，`run_init_process` 执行 `/init` |
| Linux `fs/binfmt_script.c` 和 `fs/binfmt_elf.c` | `load_script` 处理脚本首行的解释器，`load_elf_binary` 装载 ELF。这里的 `/bin/sh` 来自 BusyBox |
| Buildroot `fs/cpio/init` | `/bin/mount` 将 devtmpfs 挂载到 `/dev`，重开控制台后 `exec /sbin/init`。exec 替换当前程序，PID 保持为 1 |
| BusyBox 1.37.0 `init/init.c` | `parse_inittab` 读取 [inittab](../../board/virt/overlay/etc/inittab)，`run_actions` 依次执行 sysinit，再启动 respawn 服务，并负责回收子进程 |

这里 `mount(2)` 在 `fs/namespace.c`，`execve(2)` 在 `fs/exec.c`，子进程创建与回收可从 `kernel/fork.c` 的 `kernel_clone` 和 `kernel/exit.c` 的 `do_wait` 观察。内核从启动归档生成文件时使用内部 VFS 接口，没有启动用户态 cpio 进程。

## 启动次序与故障边界

1. `sysinit` 挂载 proc、sysfs 和 `/run` 的 tmpfs，设置主机名，再执行 [aios-data](../../board/virt/overlay/etc/aios-data) 的 `start` 分支。脚本等待 `/dev/vda`，尝试将 ext4 挂到 `/data`。它不格式化设备。若挂载成功，会在 `/run` 写入标记。
2. `respawn` 分别启动 [Core](../../src/main.cpp) 和 [Shell](../../src/shell.cpp)。这里没有通用 rcS 服务集，也没有串口 getty 竞争输入。Core 要通过 `/proc/1/exe` 核实自己由 BusyBox PID 1 启动。若 proc 挂载失败，来宾 Core 会在启动检查时退出。Shell 能显示欢迎语并执行本地命令，`status` 则无法正常完成。
3. 若仅数据盘缺失，Core 仍可启动。它比较根目录与 `/data` 的设备号，挂载缺失时禁用对象存储，避免将数据误写入内存根目录。此时 `status` 可见 `storage=unavailable`，对象操作返回 `storage` 错误。详见 [09 VirtIO 与 ext4](09-virtio-ext4.md)。
4. 收到关机或重启请求后，BusyBox 运行 `shutdown` 动作。`aios-data stop` 发现挂载标记后执行 `sync`，尝试将数据卷重新挂为只读。下次启动时 `/run` 重新创建，`/data/objects` 中的[对象记录](07-objects.md) 由再次挂载的同一块盘提供。

## 实验　区分进程重启与整机重启

执行 `make run`，等几秒后依次输入 `uptime`、`watch` 和 `status`，记下两个 PID 和订阅数。在空提示符按 Ctrl+D，TTY 的行规程将此次读取作为 EOF 返回。Shell 正常退出，BusyBox 回收并重启 Shell。看到欢迎语后再次输入 `status` 和 `uptime`。

| 观察项 | Ctrl+D 后 | 执行 `reboot` 后 |
| --- | --- | --- |
| Linux 启动头与运行时间 | 没有新启动头，运行时间继续增长 | 重新打印启动头，时间重新计起 |
| Shell 与 Core | Shell PID 变化，Core PID 保持 | 两者都随系统重新启动，PID 数字可能被复用 |
| 当前 Shell 的订阅 | 随原连接关闭而释放 | 重启后需要重新订阅 |
| 已提交的对象 | 仍可读取 | 挂载同一数据盘后仍可读取 |

最后执行 `poweroff`。若要验证对象恢复和无盘启动，运行 `make test`。[自动实验](../../tools/test-boot.py) 使用独立的临时数据盘，覆盖来宾重启、重新创建 QEMU 进程和缺盘三种情形。交互链路见 [04 串口与 Core](04-core-shell.md) 和 [08 Shell 事件](08-shell-events.md)。
