# 02 从 ARM64 入口到第一个用户进程

阅读基线为 Linux 6.18.7。内核源码在构建机 `~/aios/output/build/linux-6.18.7`。先读 `Documentation/arch/arm64/booting.rst`，再对照 [启动命令](../../tools/run.sh)。QEMU 直接装载 Image，准备设备树与 initramfs。这条实验路径省去了实体板的 Boot ROM、DDR 初始化、固件和引导器移植。

## 硬件描述与地址转换

- QEMU 的 virt 机型提供虚拟 CPU、内存、中断控制器、定时器、PL011 和 PSCI 接口。内核通过设备树获知内存布局、外设及中断资源。`/chosen` 携带命令行和 initrd 的起止地址。传给内核的 x0 是扁平设备树的物理地址。QEMU 初始停机时 PC 可能仍在引导代码里，要到内核入口再看 x0。
- `arch/arm64/kernel/head.S` 中的 Image 头跳转到 `primary_entry`。观察 `preserve_boot_args` 如何保存参数、`__pi_create_init_idmap` 如何建立临时恒等映射，以及 `__cpu_setup`、`__primary_switch`、`__primary_switched` 如何过渡到内核虚拟地址并调用 `start_kernel`。
- `init/main.c` 的 `start_kernel` 调用 `setup_arch`。在 `arch/arm64/kernel/setup.c` 中找到设备树的早期扫描，再回到通用代码跟踪内存管理、调度器、中断、定时器和控制台初始化。此时尚无用户程序发起系统调用。

## 从内核线程到用户态

`rest_init` 通过 `user_mode_thread(kernel_init, ...)` 创建 PID 1，随后启动 kthreadd。PID 1 先在内核态执行 `kernel_init_freeable`，经 `do_basic_setup` 执行各级 initcall，等待 initramfs 就绪，再由 `console_on_rootfs` 打开 `/dev/console` 并复制为 0、1、2。

`rdinit=/init` 指定早期用户空间程序。`run_init_process` 从内核内部调用 `kernel_execve`。此后由用户态启动的程序才会通过系统调用进入 `fs/exec.c`。首次 exec 保留 PID 1 并切换地址空间。若未能访问早期 init，内核可能进入 `prepare_namespace` 寻找其他根文件系统。AIOS 的根目录一直使用解包后的 initramfs。v0.0.2 新增的 `/dev/vda` 专供 `/data`，所以即使串口日志已经列出块设备，也要先检查 cpio 里的 `/init` 与执行权限。详见 [03 从 initramfs 到 BusyBox init](03-initramfs.md)。

## 用串口定位阶段

| 现象 | 先检查 |
| --- | --- |
| 完全无输出 | Image 架构、调试模式是否仍处于暂停、PL011 地址和 earlycon 参数 |
| 早期有输出，切换控制台后停住 | `CONFIG_SERIAL_AMBA_PL011_CONSOLE`、设备树、`console=ttyAMA0,115200` |
| 解包失败 | initramfs 文件校验、`CONFIG_BLK_DEV_INITRD` 和 `CONFIG_RD_GZIP` |
| 输出已到 Run /init 但没有提示符 | 脚本解释器、devtmpfs、BusyBox inittab、数据盘等待时间，以及 Shell 的 ELF 和降权错误 |
| 能运行 version 但 status 失败 | [Core 的启动检查与本地 IPC](06-ipc.md)，包括 /proc、/run、Unix 套接字和权限 |
| status 返回 storage=unavailable | [VirtIO 块设备与 ext4](09-virtio-ext4.md)，检查 vda 探测和 /data 挂载 |

`earlycon=pl011,0x09000000` 对应本机型的早期轮询输出。正式驱动初始化后，PL011 作为 TTY 支持双向通信。早期能打印并不能证明中断接收已经工作。用 `make test` 的串口日志对照上述分界点，再按 [调试说明](../../DEVELOPMENT.md#内核调试) 在 `start_kernel`、`kernel_init`、`run_init_process` 处依次观察。此版关闭内核基址随机化以方便对照符号，适用于隔离的开发镜像。

## 为什么写了配置却没有生效

v0.0.1 首轮配置中写了 `# CONFIG_VT is not set`，编译日志却出现 `drivers/tty/vt/vc_screen.o`。对照最终的 .config 发现 VT 仍然开启。Linux 6.18.7 的 `drivers/tty/Kconfig` 将该选项的提示条件写为 `if EXPERT`，在不满足条件时默认值生效。第二轮显式启用了 `CONFIG_EXPERT`，再关闭 VT、图形输入、块设备和 EFI。内存中的 initramfs 仍需要 `CONFIG_BLK_DEV_INITRD`。这个选项和块设备层可以分别配置。

v0.0.2 的[内核配置片段](../../board/virt/linux.config) 重新启用 `CONFIG_BLOCK`、VirtIO 和 ext4 来持久化对象。Unix 域套接字需要 `CONFIG_NET` 和 `CONFIG_UNIX`，当前仍关闭 `CONFIG_INET` 和网卡驱动。对比导出的完整配置可以看到两组依赖。

```sh
grep -E 'CONFIG_(EXPERT|VT|BLOCK|EFI|BLK_DEV_INITRD|SERIAL_AMBA_PL011|ARM_GIC_V3|ARM_PSCI_FW)(=| )' out/images/linux.config
grep -E 'CONFIG_(NET|UNIX|INET|NETDEVICES|PCI_HOST_GENERIC|VIRTIO_PCI|VIRTIO_MMIO|VIRTIO_BLK|EXT4_FS)(=| )' out/images/linux.config
```

排查驱动问题时，先比对配置片段、最终配置和实际编译的对象文件。即使某个符号已经写入配置片段，也要确认其依赖和上级菜单满足要求。
