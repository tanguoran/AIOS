# 01 在 ARM64 上为 ARM64 构建

先区分三台机器。Mac 负责启动两台互相独立的虚拟机。Debian 构建机运行 GCC 和构建脚本，QEMU 目标机从 Linux Image 与压缩的 initramfs 启动，并另接一块保存对象的虚拟数据盘。即使三者都是 ARM64，也不能把 macOS 生成的 Mach-O 程序复制到 Linux 中运行。Debian 和目标机也可能有不同的 ELF 解释器、libc 和头文件版本。

## 从配置到工具链

1. [defconfig](../../configs/aios_defconfig) 给出选择，Buildroot 的 Kconfig 解析依赖，生成完整的 `output/.config`。例如选择 `BR2_TOOLCHAIN_BUILDROOT_CXX` 才会启用内部符号 `BR2_INSTALL_LIBSTDCPP`，进而满足 `aios-core` 的可选条件。实际值要在生成文件里核对。
2. 构建机先编译 Binutils 和第一阶段 GCC。Linux 的 `make headers_install` 导出用户态 ABI 所需的头文件，musl 用这些头文件和第一阶段编译器生成 C 库。随后构建带 C++ 前端和运行库的最终 GCC。这里使用的内核头文件与目标内核同源。
3. Buildroot 的 `output/host` 放运行在构建机上的编译器和工具。`output/staging` 指向目标 sysroot，供编译和链接使用。`output/target` 是准备用于打包的用户空间目录。设备节点、属主和部分权限还要由镜像步骤设置，直接复制 target 不能完整复现 RootFS。
4. 本仓库是一个 `BR2_EXTERNAL` 外部树。[包描述](../../package/aios-core/aios-core.mk) 通过 `generic-package` 接入依赖图，`TARGET_CONFIGURE_OPTS` 把目标 C++ 编译器、链接选项等传给 [src/Makefile](../../src/Makefile)。v0.0.2 仍用一个 Buildroot 包，编译出的两个独立程序分别安装到 `/usr/bin/aios-core` 和 `/usr/bin/aios-shell`。随后应用 overlay，最后由 fakeroot 和 cpio 打包。
5. [构建脚本](../../tools/build-linux.sh) 在构建机的临时文件里生成 32 MiB 的空 ext4 文件系统，经 `e2fsck -fn` 检查后导出 `data-empty.img.gz`。首次运行时，[数据盘脚本](../../tools/data_disk.py) 校验并展开模板。后续启动沿用已有数据盘。对象文件不进入 initramfs，详见 [09 数据盘与 ext4](09-virtio-ext4.md)。

## 用户态如何找到内核

先检查 `out/images/core-elf.txt` 的 Machine 和程序头，再用下方的 `readelf` 命令同时核对两个程序。本版使用静态 musl，Core 和 Shell 应为 AArch64，且没有 INTERP 和 NEEDED。切换到动态链接后，ELF 的程序头会告诉内核从哪里加载解释器，动态库由解释器继续装载。内核 `fs/binfmt_elf.c` 中的 `load_elf_binary` 负责处理 ELF。可执行文件存在却报告找不到文件时，先查解释器路径。

用户程序调用 libc 函数。真正进入系统调用时，AArch64 使用 x8 存放调用号、x0 到 x5 传递参数、`svc #0` 触发异常，结果经 x0 返回。可从 Linux 6.18.7 的 `arch/arm64/kernel/entry-common.c` 中 `el0_svc` 跟到 `arch/arm64/kernel/syscall.c` 中 `do_el0_svc`，再查 `fs/read_write.c` 的 `SYSCALL_DEFINE3(read, ...)`。不要把库函数名直接当作系统调用名。

## 动手核对

在 Mac 的项目根执行以下命令。构建机需要处于 Running 状态。

```sh
.cache/lima/bin/limactl shell --workdir / aios-build
cd ~/aios
make -s -C output show-targets
output/host/bin/aarch64-buildroot-linux-musl-g++ -print-sysroot
readelf -hld output/target/usr/bin/aios-core output/target/usr/bin/aios-shell
grep -E 'AIOS_CORE|TOOLCHAIN_BUILDROOT_CXX|INSTALL_LIBSTDCPP|STATIC_LIBS' output/.config
ls -la output/build/aios-core-*/.stamp*
exit
```

Buildroot 通过 `.stamp_*` 记录解包、配置、编译、安装进度，通常无法自动推断源码变更影响到的所有下游包。项目每次重新构建本地包。仅修改内核配置片段时，脚本先执行 `linux-dirclean`。外部树的 `configs`、`Config.in`、`external.mk` 或 `external.desc` 改变，或 overlay 路径被删除时，脚本清理构建机中的目标树。排查失败时向上找第一条出错命令，末尾的 make 退出码只说明失败已传到顶层。

在 Mac 的项目根执行 `python3 tools/check-image.py`，可离线核对实际打包的两份 ELF、启动脚本、设备节点和 BusyBox 链接。接着看 [02 ARM64 启动](02-arm64-boot.md) 与 [03 initramfs](03-initramfs.md)。
