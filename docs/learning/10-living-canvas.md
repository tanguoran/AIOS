# 10 从一次点击到 UTM 显示下一帧

用 v0.0.3 的拍摄清单做实验。点击第二项后，有两条可以独立观测的路径。一条使屏幕上出现对勾，另一条使重启后的画布仍能读回勾选。先分清这两条路径，就能定位出现了画面却没有保存，或已经保存却没有更新画面的问题。

```text
UTM → USB tablet → xHCI → HID → input → evdev → poll/read
                                                     ↓
                                              Canvas::input
                                            ↙              ↘
                     CoreClient → AF_UNIX → Core           Canvas::render
                                             ↓                ↓
                                          Store            Raster → pwrite
                                             ↓                ↓
                                    ext4 → virtio-blk     fbdev → DRM/KMS → virtio-gpu → UTM
```

## 先确定谁拥有设备

v0.0.3 使用 ARM64 virt、VirtIO GPU 和 USB 3.0，传入 `aios.canvas=1 video=1280x800-32`。v0.0.4 的[打包脚本](../../tools/package-utm.py) 改用 `aios.canvas=protocol`，见[新工作台](13-protocol-workbench.md)。本章实验可用保留的旧包或 `make test-canvas` 复现。BusyBox [inittab](../../board/virt/overlay/etc/inittab) 用 `once` 调用 [aios-display](../../board/virt/overlay/etc/aios-display)。脚本检查 `/proc/cmdline` 后才执行图形进程。开发用的 `make run` 和 `make debug` 没有图形参数，适合观察串口与 Core，不能用来触发下面的图形断点。

[Canvas::run](../../src/canvas.cpp) 最多等 4 秒让第二个输入节点出现。显示后端打开帧缓冲和事件设备，清空附加组后依次调用 `setgid(1000)` 和 `setuid(1000)`，再加载字形与媒体。已打开的描述符被保留。这个进程仍有读取这些设备输入和写屏的能力，不应加载不可信插件。降权后定期扫描只能重新打开有权限访问的设备，热插拔支持有限。图形进程异常退出后可继续用独立的串口 Shell 排查。

内核启动时，`drivers/rtc/rtc-pl031.c` 的 `pl031_read_time` 读取虚拟 RTC，`CONFIG_RTC_HCTOSYS` 初始化系统时间。画布时钟用 `std::time`，默认显示 UTC+9，单击切换 UTC。动画和视频用 `clock_gettime(CLOCK_MONOTONIC)`，避免墙上时间跳变导致播放进度突变。

## 输入包与对象选取

[Display::State](../../src/display.cpp) 用 `openat` 非阻塞打开 `/dev/input/event*`。先用 `EVIOCGABS` 取得各轴实际范围，避免假定 UTM 的坐标单位就是像素。Linux 6.18.7 的 `drivers/hid/hid-input.c:1543` 中，`hidinput_hid_event` 将 HID 用途映射到输入事件。`drivers/input/evdev.c:556` 中的 `evdev_read` 负责把事件交给用户进程。

一次点击可能先收到 `BTN_LEFT`，再收到本次点击的 `ABS_X` 和 `ABS_Y`。等 `SYN_REPORT` 才提交这组坐标与按键，先移动再处理按下，避免点中上一个位置。相对鼠标则累加 `REL_X/Y`。出现 `SYN_DROPPED` 时先丢弃不完整的报告，到同步边界用 `EVIOCGABS` 和 `EVIOCGKEY` 恢复绝对位置和按键状态。

画布把设备坐标反算到 1280 × 800 的逻辑区域。每次绘制建立命中矩形，按下时从顶层往下查找并记录拥有者。位置移动超过阈值进入拖动，释放时不会又触发一次点击。重组、隐藏或聚焦后重新生成命中矩形。触发弹窗时清除下层命中区域。

## 从对勾追到持久数据

首次启动缺少 `canvas_checks` 时以 1 表示第一项选中。第二项对应位 1，点击后 `1 ^ (1 << 1) = 3`。[CoreClient](../../src/canvas_core.hpp) 通过 `/run/aios.sock` 发送 `1 object.put canvas_checks 3`。Core 用套接字对端凭据找到 UID 1000 的对象，执行[原子写入](07-objects.md)。图形进程只保留小整数和确认状态。未收到有效确认时显示「当前会话」，不能依据对勾判断已经落盘。

在同一台图形来宾的串口执行 `get canvas_checks`。全新测试盘第一次修改后应读到修订号 1、值 3。按 `C` 两次只修改可见性。重启后用 `object.get` 读取位图，布局、照片页码和播放位置回到初值。这个原型没有订阅外部对该键的修改，多个写者可能覆盖彼此。继续追磁盘可以读[从 put 跟到 VirtIO](09-virtio-ext4.md)。

## v0.0.3 的装饰轮廓与清晰内容如何共存

本节分析旧版「体素调节」和名为 `voxel` 的绘制函数。它们控制方块装饰。后续设计中体素（VU）专指[最小逻辑布局单位](../architecture.md#画布绘制粒度)。下面的颗粒间距、阴影和浮雕参数均不能用作 VU 的定义或换算依据。

- `Canvas::rim` 以 9 至 27 个逻辑像素作为边缘单元间距。单元从附近图像取色，用稳定的伪随机值控制位置和高度。聚合约 650 ms，完成时跳过内部单元。离散程度为零时可收起外围颗粒。时钟数字单独按七行网格排布。
- [Raster::voxel](../../src/raster.cpp) 根据高度投影顶面和侧面，加上边缘高光与投影。这是 2.5D 软件光栅化。遮挡依赖绘制顺序，没有三维体积存储或逐像素深度测试。
- `Raster::text` 使用[构建时](../../tools/type-atlas.mm)生成的 64 × 64 灰度字形掩码，按字号过滤覆盖率后与背景混合。只包含固定标签所需的字和可打印 ASCII。新增中文标签时也要更新字形表。
- `Raster::blit` 用目标像素中心回查图像并做双线性插值。普通视图居中裁切并处理阶梯边角，聚焦时按原比例放入可用区域。尺寸缩放仍会改变细节，颗粒大小不参与内部纹理的采样比例。照片和视频共享此路径，解码与缓存见[媒体实验](native-media.md)。

## 为什么已经有 fb0 仍会黑屏

初次调试时串口能看到 DRM 注册了 fb0，虚拟机显示面仍没有出现画布。创建帧缓冲、写入内存、把缓冲区接到活动的显示输出是三个步骤。本配置未使用图形文本控制台。修复是在打开 `/dev/fb0` 后用 `FBIOGET_VSCREENINFO` 读取模式，再带 `FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE` 调用 `FBIOPUT_VSCREENINFO`，即使尺寸相同也重新提交一次。最后用 `FBIOGET_FSCREENINFO` 读取行跨度和存储范围。

本次串口实测 `1280x800 32 bpp stride=5120 RGB offsets=16,8,0`。一个画面需要 4,096,000 字节。设备坐标为 (x, y) 时地址偏移为 `(y + yoffset) * line_length + (x + xoffset) * 4`。只有行跨度和通道布局都匹配才能整帧直接写，其他受支持布局需逐行处理。显示端检查可见范围和 `smem_len`，无法处理的格式明确退出。

本次选择 `pwrite` 并处理短写与 `EINTR`。fbdev 的写路径可报告修改范围，后续工作仍可能异步完成。单次写入返回不代表屏幕已完成扫描。相同驱动的映射写入使用延迟脏页处理，源码设置 `fbdefio.delay = HZ / 20`。只计算每秒提交 25 个整帧的应用层流量就有 102.4 MB/s，这个数是带宽估算，实际帧率和端到端时延仍需测量。

### Linux 6.18.7 阅读顺序

| 观察点 | 本次内核源码 |
| --- | --- |
| 重新激活模式 | `drivers/video/fbdev/core/fbmem.c:232` 的 `fb_set_var`，`drivers/gpu/drm/drm_fb_helper.c:1326` 的 `drm_fb_helper_set_par` |
| 写入范围转换为损伤矩形 | `drivers/gpu/drm/drm_fb_helper.c:676` 的 `drm_fb_helper_damage_range` 和同文件的 `drm_fb_helper_damage_work` |
| 通知 DRM framebuffer | `drivers/gpu/drm/drm_fbdev_shmem.c:107` 的 `drm_fbdev_shmem_helper_fb_dirty`，同文件第 191 行配置延迟写入 |
| 绑定输出与更新区域 | `drivers/gpu/drm/virtio/virtgpu_plane.c:231` 的 `virtio_gpu_primary_plane_update`，注意 inactive 分支和 `needs_modeset` |
| 从来宾缓冲区传输并刷新 | `drivers/gpu/drm/virtio/virtgpu_vq.c:747` 的 `virtio_gpu_cmd_transfer_to_host_2d` 与第 692 行的 `virtio_gpu_cmd_resource_flush` |

这些是源码阅读入口，跨工作队列的执行不能用一条同步调用栈解释。本机已将上述文件取到 `.cache/kernel-src/`，可与 `out/images/vmlinux` 对照。检查配置时注意 `CONFIG_FB` 关闭仍可有 DRM 提供的 fbdev 兼容设备，核对 `CONFIG_FB_CORE`、`CONFIG_FB_DEVICE`、`CONFIG_DRM_FBDEV_EMULATION` 和 `CONFIG_DRM_VIRTIO_GPU_KMS`。

## 复现实验和排查

```sh
make test-canvas
grep -E 'virtio_gpu|USB Tablet|USB Keyboard|Canvas |canvas:|rtc-pl031' build/logs/canvas-serial.log
open build/logs/canvas-home.png build/logs/canvas-coarse.png
```

[测试程序](../../tools/test-canvas.py) 用临时盘启动 HVF 来宾。QMP 的输入进入虚拟 USB 设备，`screendump` 读取虚拟显示输出。对比 `canvas-restored.ppm` 与 `canvas-coarse.ppm` 时，边缘应变化，照片内部从 (195, 322) 开始的 400 × 198 区域逐字节相同。视频测试单独比较播放中的两帧。重启后从串口检查 `checks=3 core=1`。这些检查覆盖来宾路径，UTM 窗口的缩放与输入转发还要单独观察。

黑屏先查 `virtio_gpudrmfb`、模式与 `Canvas ready` 三处。画面静止但无输入时查 USB 枚举、`event*` 打开记录和降权时序。能操作却无法保存时用同一虚拟机的串口检查 `status` 和 `get canvas_checks`，避免误读另一台调试机的空盘。
