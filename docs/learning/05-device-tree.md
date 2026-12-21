# 05 从设备树找到 PL011

相机驱动 bring-up 时常先对照板级资源，再调 probe，最后查中断和数据链。把同样的方法用到这台 QEMU virt 上。这里可以完全复现实验，不需要接触物理寄存器。

## 导出硬件描述

在项目根目录运行，确保 `make setup` 准备的构建机已启动。QEMU 写出设备树后退出，不启动内核。串口连接空后端，外设本身仍然存在。

```sh
mkdir -p build
.cache/qemu/bin/qemu-system-aarch64 \
  -machine virt,accel=hvf,dumpdtb=build/virt-hvf.dtb \
  -cpu host -smp 2 -m 512 -nodefaults -nic none \
  -serial null -display none -monitor none
.cache/lima/bin/limactl shell --workdir / aios-build -- \
  dtc -q -I dtb -O dts <build/virt-hvf.dtb >build/virt-hvf.dts
grep -A8 -E 'pl011@9000000 |intc@8000000 |apb-pclk |psci |memory@40000000 ' build/virt-hvf.dts
```

这里刻意省略了内核、initramfs 和数据盘，只观察基础机型。不能据此推断实际内核的装载地址或 initrd 的位置。启动时引导代码还会更新设备树。不同 QEMU 版本和加速方式的设备树可能不同，随机种子也会变化。

## 本机实测与源码对照

| 节点 | 观察值 | 解释 |
| --- | --- | --- |
| memory@40000000 | `reg = <0 0x40000000 0 0x20000000>` | 根节点用两个 32 位 cell 表示地址和长度。RAM 从 1 GiB 地址开始，长度 512 MiB |
| pl011@9000000 | `reg = <0 0x9000000 0 0x1000>` | 4 KiB MMIO 窗口，起点对应 earlycon 参数 |
| pl011@9000000 | `interrupts = <0 1 4>` | GIC 的 SPI 编号 1，高电平触发。硬件 INTID 为 33。本次启动日志中 Linux IRQ 为 13，由内核独立分配 |
| apb-pclk | `clock-frequency = <0x16e3600>` | 24 MHz。按 phandle 追踪 UART 和 APB 两路时钟引用 |
| intc@8000000 | `arm,gic-v3` | Distributor 基址 0x08000000，Redistributor 区域从 0x080a0000 开始 |
| aliases 和 chosen | `serial0` 与 `stdout-path` 都指向 `/pl011@9000000` | 对照命令行的 ttyAMA0 和内核串口注册日志 |
| psci 和 cpu@1 | `method = "hvc"`、`enable-method = "psci"` | 第二个 CPU 上线及系统电源操作经 PSCI 接口转交虚拟化层 |

沿 Linux 6.18.7 的 `drivers/tty/serial/amba-pl011.c` 找到 `pl011_init` 和 `pl011_ids`。这里的 ARM PrimeCell 设备通过 AMBA 总线匹配。进到 `pl011_probe` 后看 `pl011_setup_port`。它通过 `devm_ioremap_resource` 建立内核可访问的映射，分别把资源物理起点和映射后的地址存入 `mapbase` 和 `membase`。设备树的物理地址不能当普通 C 指针使用。

`pl011_register_port` 屏蔽并清理中断，再通过 `uart_register_driver` 和 `uart_add_one_port` 接入串口核心。输入到来时可在 `pl011_int` 查看中断状态，再跟到 `pl011_rx_chars`。驱动完成 MMIO 和 IRQ 处理，用户态从文件描述符 0 发起 `read(2)`，两者由 TTY 缓冲区衔接。对照 [Core 与 Shell](04-core-shell.md) 跟踪到命令分派。

关机则在 `drivers/firmware/psci/psci.c` 查看 `psci_sys_poweroff`、`invoke_psci_fn` 和 `__invoke_psci_fn_hvc`。把 Shell 发给 Core 的 [IPC 请求](06-ipc.md)、Core 发给 PID 1 的信号、BusyBox 发起的 `reboot(2)` 和 PSCI 的 SYSTEM_OFF 串起来，可以区分用户态、操作系统和虚拟化层的职责。

## 对比串口与数据盘的发现方式

运行过 `make test` 后，可以从 Mac 查看设备树和 v0.0.2 默认 HVF 测试的已有日志。

```sh
grep -E 'pl011@9000000 |pcie@|virtio_mmio@a000000 ' build/virt-hvf.dts
grep -E 'ttyAMA0 at MMIO|virtio-pci|virtio_blk.*vda' build/logs/phase2-hvf-serial.log
```

PL011 的设备树节点直接给出 MMIO 与 IRQ 资源。[命令行启动脚本](../../tools/run.sh) 则以 `virtio-blk-pci` 添加对象盘。内核通过 PCI 主桥枚举设备，再由 VirtIO 块驱动注册 `vda`。设备树中的 `virtio_mmio@` 节点描述另一种传输方式，仅凭它们无法判断数据盘是否已接入。继续跟踪 [09 VirtIO 与 ext4](09-virtio-ext4.md)。
