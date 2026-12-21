# 19　从图元到可交互的指针时钟

**实验目标**　跟踪一次画布提交、一次走时和一次点击。它们共用本地场景树，触发更新的原因不同。跟踪时建议先读[场景事务](11-canvas-protocol.md)和[上一版工具入口](18-proactive-canvas.md)。协议范围见 [Canvas Protocol 0.2](../canvas-protocol-0.2.md)。本文描述代码路径和预期现象，实测环境与结果单列在[研发记录](../progress.md)。

## 1　哪些部分由提交者决定

**表盘由提交方逐个给出图元，来宾没有预写的指针时钟卡片。** 两个实验复用同一组几何数据，改变了组件的封装边界。旧的 `clock` 预设仍走独立的 0.1 兼容路径，两个实验都不调用它。

| 实验入口 | 提交给 `canvas_apply` 的内容 | 用 `canvas_inspect` 检查 |
| --- | --- | --- |
| UTM 第一串口，`make dial02` | [组合脚本](../../tools/compose-dial.py)独立计算刻度、构造 70 个图元，直接创建普通窗口 `workspace`，左上角为 `(56, 15)`。只有秒针开关复用临时定义 `local/Toggle` | 公开五个节点。窗口下有画区、时间文字、开关实例和复位按钮。画区报告 `mark_count=70` |
| QEMU 模拟 HTTPS，`make test-canvas02` 的第一项 | [固定工具响应](../../tools/analog.json)在同一批中声明整棵树为 `Dial`，再创建一个 `local/Dial`，左上角为 `(8, 15)` | 公开一个实例根，四个私有后代仍在本地渲染。空目录里直接引用 `local/Dial` 会缺少依赖 |

UTM 的请求不含 `local/Dial`。在宿主打开生成的 `out/host/dial.json`，检查 `ops[0].node.children` 中的 `face`、`time`、`seconds`、`reset`，可逐个修改图元和控件。下图从两个入口共用的处理函数开始。

```text
canvas_apply → ai::execute → batch
  ├─ 新定义 → Prefabs::define
  ├─ 普通节点与实例 → Prefabs::expand → parseNode → composition::compile
  └─ 候选 Runtime::apply → 校验布局与占位 → 一起发布目录与场景
                                                 ↓
          UI::draw → UI::element → UI::graphic / UI::control
                                                 ↓
                 Display::present → /dev/fb0 → DRM → VirtIO GPU
```

1. [工具适配器](../../src/ai_tools.cpp)核对场景、视口、目录修订和用户的绘制偏好。`Presentation::Compose` 排除旧预设入口。问题里出现“指针”或“秒针”可以引导模型使用组合协议，几何参数仍须由请求提供。
2. [Prefab 目录](../../src/prefab.hpp)在副本中解析定义、参数、插槽和依赖。[组合校验](../../src/composition.hpp)把局部状态名解析到实例作用域。两个实例可以都声明 `showSeconds`，每个开关只改自己那一份。状态默认值来自定义，当前值保存在运行时节点中。
3. [Runtime](../../src/protocol.cpp)在候选树中检查绑定类型、层级、尺寸和预算。适配器复核工作区、遮挡与所有权后才发布。`committed` 表示场景事务成功，是否出图还要看帧缓冲。公开检查沿普通节点递归，遇见预制件实例时止于实例根。

树内的 `graphic` 按顺序绘制 70 个标记。背景矩形和表盘圆各一个，刻度线 60 条，数字 4 个，指针 3 条，中心点一个。刻度与指针没有独立节点 ID，只有需要绑定的指针带有 `key`。另有独立的时刻文字、开关和复位按钮。

**保存与重开**　保存的对象是定义。UTM 实验可以单独导出 `local/Toggle`，外层窗口与 70 个图元不会随开关存盘。预览、确认、按 UID 保存和冷启动后重绑见[第 20 章](20-prefab.md)。

## 2　一次采样怎样驱动三根指针

[Session::updateClock](../../src/protocol_main.cpp)读取 `std::time(nullptr)`，加九小时后使用 `gmtime` 拆成东京本地时分秒。设从本地午夜起的秒数为 `s = 3600h + 60m + sec`。本帧的所有图元和文字共用这个值，跨分钟时可以避免几根指针读到不同的时刻。

| 绑定源 | 变换 | 东京时间 03:15:30 时的预期 |
| --- | --- | --- |
| `timeA.hour` | `(s % 43200) / 120` 度 | 97.75° |
| `timeA.minute` | `(s % 3600) / 10` 度 | 93° |
| `timeA.second` | `(s % 60) × 6` 度 | 180° |
| `timeA.hms` | 两位时分秒 | `03:15:30` |

在 [UI::binding 与 UI::graphic](../../src/protocol_ui.cpp) 中，旋转的最终角度是静态角度加上绑定角度。窗口坐标的 y 轴向下，正角度产生顺时针旋转。初始线段指向 12 点，设某一端点相对旋转中心 `(px, py)` 的偏移为 `(dx, dy)`，角度换算为弧度 `θ`。

```text
x′ = px + cos(θ) × dx − sin(θ) × dy
y′ = py + sin(θ) × dx + cos(θ) × dy
```

例如秒针从 `(20, 20)` 指向 `(20, 5)`，半分钟时末端应落在 `(20, 35)`。改变 `pivot` 会改变旋转中心。将三条线起始方向全部改成向右，则整块表盘读数会偏转 90°。这是区分绑定错误与初始几何错误的一个小实验。

事件循环用 `Display::next(e,100)` 等待输入，空闲时也会醒来采样。绘制遇到有效的时间绑定会设置 `liveSeconds`，下一次发现秒值改变就请求重绘。每次按墙上时间重新计算，忙时可能跳过某个秒值。100 ms 是输入等待预算，无法据此推断精确出帧时间。关掉秒针后，分针、时针与文字的绑定仍在运行。

## 3　VU、裁剪与像素

画布按 160 × 100 VU 居中适配，比例 `unit = min(W / 160, H / 100)`。`cp::project` 分别对左右边界取整，再相减得到宽度。这样相邻组件在 8.5 像素每 VU 时依然共用同一条边界。`graphic` 内允许小数，先旋转再映射到显示坐标。`UI::element` 递归求父级裁剪区与自身矩形的交集。绘制和命中都受交集限制。

以 1280 × 800 的来宾为例，每 VU 对应 8 像素。画区相对窗口偏移 `(4, 3)`，圆心位于画区内 `(20, 20)`。UTM 的窗口宽 48 VU，左边界 `(160 − 48) / 2 = 56`，圆心为 `((56 + 4 + 20) × 8, (15 + 3 + 20) × 8) = (640, 304)` 像素。QEMU 模拟 HTTPS 实验的左边界为 8 VU，圆心为 `(256, 304)` 像素。检查图像时用来宾画面坐标，UTM 的缩放会改变宿主窗口中的像素距离。

[Raster::segment](../../src/raster.cpp)对像素中心求到有限线段的最短距离，用边缘覆盖率绘制亚像素线宽。`Raster::rounded` 使用圆角矩形的有符号距离，圆和点对应圆角半径等于半边长的正方形。文字继续使用字形覆盖率图集，旋转文字采用逆映射采样。图元顺序会影响遮挡，中心点放在最后可以覆盖几根指针的交点。

拖动时窗口左上角吸附到原点 `(2, 0)`、间隔 3 VU 的网格。48 × 64 VU 的窗口必须满足 `12 ≤ y ≤ 86 − 64 = 22`，因此允许的最大 y 格点为 21。拖到 `(18.25, 22.75)`，预览和落点应同为 `(17, 21)`。松手提交一次 `move`，场景修订递增。图元内部坐标保持不变。

## 4　开关如何改变秒针

```text
evdev → Display::State::process → Input::Down → UI::hit → 保存命中
                                 Input::Up   → Session::release → 再次命中
                                                        ↓
                   UI::activate → Workbench::localEvent → Runtime::localEvent
                                                        ↓
                                      实例状态 showSeconds
                                     ↙                     ↘
                 switch 的 value                       mark/second/visible
```

- 按下时记录窗口 ID、控件 ID、动作和场景修订。抬起时要求仍在原命中范围内，并复查最上层目标与修订。移出后松开、按 Esc 取消、确认弹层占用输入或视图已移除，都不能提交这次开关动作。
- UTM 的 `local/Toggle` 从输入 `enabled` 读取外层 `state.showSeconds`。展开时，内部开关的 `changeRequested` 经出口 `changed` 连接到外层声明的 `route=local, target=showSeconds, map=value`。QEMU 的 `local/Dial` 直接为内部开关声明同样的映射。点击时按已解析的目标写回布尔值。
- 复位按钮的 `activate` 使用 `reset` 恢复初始值。运行时更新局部状态，[Workbench](../../src/protocol_scenes.cpp)重新取快照。旧快照中的节点指针随之失效，跨更新只保留 ID 和必要的值。
- 局部更新保持 `scene_rev`，不改变系统时间，也不写 Core 闹钟对象。一次点击后新画面同时反映开关与指针。再次显示秒针时按当前采样定位。数据回显本身不会发出点击。
- 滑块在拖动和键盘左右键调整时使用独立预览值。松手或键盘确认时按 `step` 量化提交，Esc 放弃。无事件映射的控件呈灰色，不登记控件命中区。

## 5　Linux 6.18.7 源码跟踪

目标为 [AArch64 与 musl](../../configs/aios_defconfig)。源码位置按项目内核版本核对，常用文件在 `.cache/kernel-src/`，其余可从同版本内核归档读取。以下是源码跟踪入口，未对这次交互做内核动态跟踪。

| 观察点 | 用户态与内核入口 |
| --- | --- |
| 墙上时间和等待超时 | [内核配置](../../board/virt/linux.config)启用 PL031 和 `RTC_HCTOSYS`。在 `drivers/rtc/rtc-pl031.c` 看 `pl031_read_time`。RTC 用于开机校时。运行中显示时刻取系统时间，等待截止时间取 `CLOCK_MONOTONIC`。ARM64 的 `arch/arm64/kernel/vdso/vgettimeofday.c` 中 `__kernel_clock_gettime` 可通过 `lib/vdso/gettimeofday.c` 的 `__cvdso_clock_gettime` 在用户态读时。回退到系统调用时可跟 `kernel/time/posix-timers.c` 和 `kernel/time/timekeeping.c` 中的 `ktime_get_real_ts64`、`ktime_get_ts64` |
| 捕获输入 | [Display::open](../../src/display.cpp)在降权前用 `openat` 打开 `/dev/input/event*`，用 `ioctl` 查询 `EVIOCGBIT`、`EVIOCGABS`。在 `drivers/hid/hid-input.c` 看 `hidinput_hid_event`，在 `drivers/input/evdev.c` 看 `evdev_events → evdev_pass_values`。完整报告触发等待队列唤醒 |
| 读取一组事件 | `poll` 在本目标上对应 `ppoll`。看 `fs/select.c` 的 `do_sys_poll → do_poll → do_pollfd` 和 `evdev_poll`。随后 `read` 经 `fs/read_write.c` 的 `ksys_read → vfs_read` 进入 `evdev_read`。用户态等 `SYN_REPORT` 到齐再生成指针事件，可以处理同一报告内按钮先于坐标到达的情况 |
| 写帧缓冲 | `Display::present → State::draw → writeAt` 向 `/dev/fb0` 发起 `pwrite`。通道布局、行跨度匹配时连续写整帧，否则转换后逐行写。内核路径为 `fs/read_write.c` 的 `ksys_pwrite64 → vfs_write`，再经 `drivers/video/fbdev/core/fb_chrdev.c` 的 `fb_write` 分派到 `fbops->fb_write` |
| 异步显示 | `drivers/gpu/drm/drm_fbdev_shmem.c` 的延迟写入宏登记损伤回调，`drm_fb_helper.c` 的 `drm_fb_helper_damage_range` 汇总修改区域，`drm_fb_helper_damage_work` 调用驱动更新。继续查看 `virtio/virtgpu_plane.c` 的 `virtio_gpu_primary_plane_update` 及 `virtio/virtgpu_vq.c` 的 `virtio_gpu_cmd_transfer_to_host_2d`、`virtio_gpu_cmd_resource_flush`。写入成功与宿主窗口可见之间还隔着工作队列和虚拟显示链路 |

一帧 1280 × 800 × 4 字节约 3.91 MiB。局部状态只改一个布尔值，当前绘制路径仍重新合成并提交整帧。评估优化时可分别测量输入唤醒、光栅化、帧写入、宿主可见四段时间。比较时间戳前先统一时基。

若本地已有内核归档和摘取的源文件，可以在项目根目录用以下命令对照配置、等待队列和系统调用编号。AArch64 使用 64 位入口，跟踪时可查 `read` 63、`pwrite64` 68、`ppoll` 73 和 `clock_gettime` 113。命中 vDSO 快速路径时，系统调用跟踪中可能看不到读时记录。

```sh
grep -E '^CONFIG_(INPUT_EVDEV|DRM_FBDEV_EMULATION|DRM_VIRTIO_GPU_KMS|RTC_HCTOSYS|RTC_DRV_PL031)=' out/images/linux.config
grep -nE 'evdev_pass_values|wake_up_interruptible_poll|evdev_poll|evdev_read' .cache/kernel-src/drivers/input/evdev.c
tar -xOf .cache/linux-6.18.7.tar.xz linux-6.18.7/scripts/syscall.tbl | grep -E '^(63|68|73|113)[[:space:]]'
```

## 6　复现实验与故障定位

在项目根目录执行以下命令。前两项在宿主检查渲染和组合。第三项按需构建镜像，依次跑 QEMU 模拟 HTTPS 和[用户预制件冷启动实验](../../tools/test-prefab-boot.py)，两项都使用临时盘，无需提供真实 API Key。

```sh
make test-render
make test-composition
make test-canvas02
```

- [宿主渲染实验](../../tools/test-protocol-render.cpp)中的 `checkComponents` 使用一根线、开关和旋转滑块。观察 8 和 16 像素每 VU 下的裁剪、命中、预览、复位、解除绑定及过期命中拒绝。刻意换用普通向量，可以检验通用渲染路径。
- [组合实验](../../tools/test-composition.cpp)在固定时间创建两个实例，检查第一块表盘隐藏秒针时第二块仍显示红色秒针。再删除整个定义包装，直接提交相同的节点树，尝试 `unbind`、`bind` 和修改描边。最后载入 UTM 要用的 `out/host/dial.json`，检查 70 个图元、开关引用和点击后的状态。
- [模拟推理实验](../../tools/test-canvas02.py)从空画布开始，先发现和检查，再提交明确列出 70 个图元的临时定义。关闭推理后按颜色识别指针，核对连续走时、移出释放、隐藏秒针后的分针变化、复位、拖动和键盘操作。这个实验验证协议、来宾绘制和输入，无法证明真实模型能独立规划这份几何。

**UTM 手工复查**　使用独立的 **AIOS Canvas 0.2** 测试包。若已有该虚拟机，先将它正常关机。在宿主执行 `make utm02` 后启动 `out/AIOS-Canvas02.utm`，等待第一串口就绪。下面的[串口工具](../../tools/utm-canvas02.py)向来宾提交声明，无需联网推理。第一次检查应确认 `drawing=available`、场景为空，`scene_rev / viewport_rev / catalog_rev` 分别为 0、1、1。若提交超时，先检查场景，不要直接重发。

```sh
python3 tools/utm-canvas02.py inspect
make dial02
python3 tools/utm-canvas02.py inspect
```

`make dial02` 每次重新生成请求，按 `begin → chunk → apply` 传输。来宾给整次上传 60 秒，消息上限 8192 字节，每块最多 96 字节再转十六进制。最后一次检查应见修订 1、1、2，窗口边界为 `(56, 15, 48, 64)`，开关引用为 `local/Toggle`。若返回 `truncated=true`，串口应答已省略节点列表。对照实际画面观察三次走时，点开关隐藏红色秒针，按复位恢复，然后拖动窗口再点开关。比较拖动前后的修订与命中。若使用真实模型，应另外检查本轮工具记录，区分模型生成、固定测试请求和串口直接提交。

| 现象 | 优先检查 |
| --- | --- |
| 接受了请求但看不到图形 | 检查 `scene_rev`、画区及父级裁剪、`visible`、填充与描边透明度，再看 `canvas: fb0 write` 错误 |
| 秒针静止或方向错误 | 在 `Session::updateClock` 检查 `secondsOfDay`，再核对 `liveSeconds`、图元键、旋转端口、初始方向和 `pivot` |
| 点击没有改变状态 | 对照按下、抬起时的 `owner / target / revision`。成功的本地操作打印 `CP local event=… type=… node=… rev=…`。若有日志仍无变化，核对开关与秒针是否绑定同一作用域的状态 |
| 复用时状态互相影响 | 检查 `parseNode` 为两个定义实例分配的状态键，以及 `Runtime::localEvent` 查到的声明节点。避免把局部状态放到进程级全局变量 |
