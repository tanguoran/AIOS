# 原生画布如何显示照片和视频

从 [prepare-media.py](../../tools/prepare-media.py)、[Media 接口](../../src/media.hpp) 和 [解码实现](../../src/media.cpp) 跟踪一帧图像。这里的素材在编译时固定，运行时无需联网。媒体包只供内置样例使用，尚未提供任意文件导入或通用视频播放。

## 从素材到 initramfs

1. Mac 上的打包脚本检查三张原图、短片与解码器的 SHA-256。三张照片直接写入资源包，不再压缩。原始来源和许可见[媒体清单](../../prototype/media/credits.md)。
2. 原短片是 8 秒、25 帧每秒、1280 × 720 的无声 H.264。宿主 FFmpeg 将每帧转为独立的基线 JPEG，保留空间分辨率和帧序，使用 `yuvj420p` 和 `-q:v 6`。源视频采用有限范围 BT.709，转码显式选择 JPEG 解码器使用的全范围 BT.601 矩阵，以减少黑位和色彩偏差。重新压缩会产生有损误差。
3. 脚本在 `build/native-assets/` 下临时生成资源包，确认有 200 帧且整包 SHA-256 匹配后，再原子替换 `media.bin`。下次命中缓存时跳过转码。目标镜像安装到 `/usr/share/aios/media.bin`。解码器直接编入 C++ 程序，来宾无需 FFmpeg 或额外的 Buildroot 多媒体软件包。

选择独立帧的代价是体积。4,518,335 字节的原短片转为 22,401,291 字节的 JPEG 序列。收益是时间轴可以任意跳转，解码一帧无需从前面的关键帧开始重放，也无需维护解码参考帧。即使一轮渲染耗时超过 40 ms，调用方也可按单调时钟的已播放毫秒数选择 `(elapsed_ms / 40) % 200`，跳过过时帧。

## 资源包与缓冲区

文件以 8 个 ASCII 字节 `AIOSMJ01` 开始。后面连续排列 203 条记录，不插入对齐填充。每条记录依次包含 4 字节小端 JPEG 长度、4 字节小端 CRC-32 和 JPEG 内容。CRC 只覆盖该条 JPEG，用于发现意外损坏。构建时的整包 SHA-256 同时覆盖记录顺序与头部。

| 记录 | 访问接口 | 原始像素尺寸 |
| --- | --- | --- |
| 0 | `photo(0)` 珠穆朗玛峰 | 2400 × 1600 |
| 1 | `photo(1)` 玉龙雪山 | 2400 × 1489 |
| 2 | `photo(2)` 马特洪峰 | 2400 × 1600 |
| 3 至 202 | `frame(0)` 至 `frame(199)` 海岸航拍 | 1280 × 720 |

`Media::open()` 先检查普通文件类型和大小，用 `mmap(PROT_READ, MAP_PRIVATE)` 建立只读映射，然后关闭文件描述符。映射的生命周期持续到 `munmap`。建立索引时遍历每条记录并验证长度、CRC 和 JPEG 尺寸，拒绝截断或多余数据。这次扫描会访问整个压缩包。像素数据等到首次请求才解码。

`stbi_load_from_memory` 在用户空间解码为 RGBA，ARM64 构建启用 NEON。逐像素取前三个通道，按 `(R << 16) | (G << 8) | B` 写入画布缓冲区。小端内存依次为 B、G、R、0。转换完成就释放临时 RGBA 缓冲区。调用方只借用返回指针，遇到空指针需跳过绘制。

- 三张照片单独缓存，全部解码后共占 45,014,400 字节，指针在 Media 销毁前有效。
- 视频复用 3,686,400 字节的单帧输出缓冲区。重复请求同一帧可直接命中，切换帧后此前借用的内容会改变。200 帧全部解码并常驻需要 737,280,000 字节。
- 以上数字仅计算输出像素。压缩包映射、解码器临时内存、光栅缓冲区和设备缓冲区还要单独核算。映射避免再复制整份压缩包，但解码、通道转换和最终绘制仍然有内存读写。

## 在 Linux 6.18.7 中追踪首次访问

| 观察点 | 源码位置和方法 |
| --- | --- |
| 创建映射 | ARM64 的 `arch/arm64/kernel/sys.c` 中查找 `SYSCALL_DEFINE6(mmap, ...)`，然后跟踪 `mm/mmap.c` 的 `do_mmap`。关注只读保护、长度和映射文件 |
| 首次读映射页 | 在 `arch/arm64/mm/fault.c` 的 `do_page_fault` 和 `mm/memory.c` 的 `handle_mm_fault` 观察缺页。映射建立后，进程仍可能需要按需建立页表项 |
| 文件系统分支 | `init/do_mounts.c` 的 `init_rootfs` 决定 rootfs 使用的文件系统。tmpfs 分支可跟踪 `mm/shmem.c` 的 `shmem_mmap` 和 `shmem_fault`。使用通用文件映射时查看 `mm/filemap.c` 的 `filemap_fault` |
| 结束映射 | `Media` 析构时调用 `munmap`，在 `mm/mmap.c` 查找同名系统调用入口。进程退出时内核也会回收其地址空间 |

用带符号的 `vmlinux` 调试时，可先在 `do_mmap` 按资源包长度 24,320,040 过滤，记录返回的映射区间，再观察落在区间内的缺页。初始化时 CRC 扫描已访问全部页，之后播放没有每帧一次的文件读取系统调用。调试 CPU 上的 JPEG 解码则需要带符号的用户态程序。

## 构建依赖和复现

| 依赖或产物 | 来源和使用方式 | SHA-256 |
| --- | --- | --- |
| stb_image 2.30 | [nothings/stb 固定提交](https://github.com/nothings/stb/blob/f0569113c93ad095470c54bf34a17b36646bbbb5/stb_image.h)，仅启用 JPEG，使用上游文件末尾的 Alternative B 公有领域授权。保留[原头文件](../../src/stb_image.h)和完整许可文本 | `594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3` |
| imageio-ffmpeg 0.6.0 macOS ARM64 wheel | [下载地址及版本](../../tools/versions.sh)，构建脚本缓存到 `.cache/ffmpeg.whl`。只抽取 FFmpeg 二进制，无需安装 Python 包 | `b1ae3173414b5fc5f538a726c4e48ea97edc0d2cdc11f103afee655c463fa742` |
| FFmpeg 7.1 | 该构建的 `ffmpeg -L` 报告 GPL-2.0-or-later。仅宿主转码使用，不随目标镜像分发。优先复用 `build/motion/ffmpeg-macos-aarch64-v7.1`，否则从已校验的 wheel 临时提取 | `6d175a4743ca50256e89a8cdd731100f9cee33bd79aeea46894d209410dc6617` |
| media.bin | 24,320,040 字节，模板版本 `AIOSMJ01` | `4900d92f879143346c90e8f6bf653866ee29b6b316cffbec7ca22dfd788bbc59` |

在项目根目录执行以下命令。首次转码要有上述 FFmpeg 二进制或缓存的 wheel。脚本本身不会访问网络。仅重跑测试时可复用通过校验的资源包。

```sh
make test-media
```

[宿主测试](../../src/test_media.cpp) 检查尺寸、RGB 通道均值、非法索引、所有 200 帧的采样指纹和循环回到第 0 帧。均值参考来自 FFmpeg 的 RGB24 解码，允许少量舍入及 JPEG 重编码误差。测试报告的时间包含抽样检查，不含渲染和显示传输。目标机的实际播放帧率必须另测。
