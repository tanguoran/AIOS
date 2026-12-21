# 29 · 顶栏、浮动输入和实际可用面积

2026-12-21，在 Apple Silicon 上编译 ARM64 Linux 6.18.7 和 Orbit 镜像，在 UTM 的 **AIOS Orbit Canvas Preview** 验证。分辨率 1280 × 800，1 VU 映射为 8 像素。此处使用 W 手动浏览，真实网页由来宾的 WPE 加载。未注入云端密钥，未向模型提交问题。[A 模式重构](../canvas-a-refactor.md)仍处于设计阶段。

## 先看同一页文档

两张截图均为 UTM 里的 [Linux 内核文档](https://www.kernel.org/doc/html/latest/)，都使用 Orbit 的最大化入口。第一张取自此前的 Orbit Web 实测，第二张来自此次独立编译的预览机。

![改动前，底部保留一行，正文只到 Internal API manuals](evidence/29-before.png)

![改动后，工作区延伸到底边，多显示四个链接和下一节标题](evidence/29-base.png)

工作区从 160 × 74 增至 160 × 94 VU。增加 3200 平方 VU，约为旧工作区的 27%。当前分辨率下多出 160 像素高度。旧图的最大化外框还受旧缓冲上限和边距影响，不能把两幅图正文高度之差全算给工具栏。

![输入过程中浮层覆盖文档的一小块，页面仍在原位置](evidence/29-open.png)

固定指针在顶栏空白处，按 `/` 输入 `what is a driver`，再按 Esc 取消。用 NSBitmapImageRep 解码 3 张原始截图，仅对比 y ≥ 48 的 1280 × 752 个像素。输入时改变 14421 个像素，包围框为 [520, 760) × [728, 792)。[取消后](evidence/29-back.png)与输入前相比改变 **0** 个像素。另用鼠标直接点击浮球测试输入。指针悬在球上时会有提示，网页失焦也可能改变边框，所以比较时要保持焦点和指针条件相同。

## 空间、遮挡和输入各归谁管

1. [workspace.hpp](../../src/workspace.hpp) 定义工作区 [0, 160) × [6, 100)。顶栏占 6 VU，网格锚点从 (2, 0) 按 3 VU 延伸。根布局允许 1 VU 定位。拖动预览和释放取相同落点。
2. [layout_planner.hpp](../../src/layout_planner.hpp) 按可用面积计费。遇到同等权限、移动代价和方向的候选，优先避开浮球外接框。没有其他位置时仍允许放在球后。收起的输入球不占整行预算。[发现和模型提示](../../src/ai_tools.cpp)、[上下文](../../src/conversation_context.cpp)、拖动和表面共享这一几何定义。回答面板展开时才报告临时遮挡。
3. [UI::draw](../../src/protocol_ui.cpp) 按场景、Orbit、系统栏、输入与回答、模态层、指针的次序绘制。半径 3 VU 的球直接混合下层 RGB，常态主体 alpha 为 162/255，悬停 220/255，编辑或停止时 244/255，图标保持清晰。透明度在来宾 CPU 上合成，帧缓冲接收合成后的颜色。
4. 输入与颜色分开计算。`UI::hit` 逆序检查已登记区域，`Hit::contains` 在像素中心测量到圆心或胶囊圆角的距离。`Hit::overlaps` 在相交矩形内取距中心最近的像素，避免透明角被算成实质遮挡。结果核验对确实被覆盖的根仍保守处理。圆内收到点击，透明角交给后面的视图。弹出可信确认时清空旧命中表。
5. [Orbit Host](../../orbit/host.cpp) 对最上层为 surface 的输入进行坐标换算。应用只拥有自身内容。最大化可覆盖整个 160 × 94 VU 工作区，外框为 1280 × 752 像素，扣除边框及标题后表面为 1272 × 704。实际缓冲上限仍为 1280 × 800。其他倍率要重新计算。F2 收起时只留下最上方的恢复入口。恢复和输入球开合都无需重新导航。

浮层仍能局部盖住内容。网页在球后照常显示，但点击球内会唤起输入。自动布局只管能测量的原生根，不会读取网页 DOM，也无法保证网页中的每个链接都避开球。滚动页面可改变两者的相对位置。

## Linux 数据流与调试入口

以下源码位置已在编译机的 Linux 6.18.7 树核对，函数链用于查源码。本次没有对每个内核函数做运行时跟踪。

| 路径 | 用户态 | 内核源码与边界 |
| --- | --- | --- |
| 输入 | [Display::next、readDevice、process](../../src/display.cpp) 对 evdev 使用 poll、read，按事件组合成按下、移动和释放 | drivers/input/evdev.c 的 evdev_events、evdev_poll、evdev_read 负责入队、可读通知和复制。窗口归属在来宾用户态判定 |
| 路由 | [主循环](../../src/protocol_main.cpp) 检查模态层、表面捕获、命中与释放，重新核对目标与修订 | 内核不会为画布分发“点击输入球”。查看 held、ui.hit、Host::input 和 capture |
| 显示 | Display::State::configure 打开 /dev/fb0，ioctl 协商分辨率与格式。draw 根据 stride 选择整帧或逐行 pwrite | drivers/video/fbdev/core/fb_chrdev.c 的 fb_ioctl、fb_write。继续查 drivers/gpu/drm/drm_fb_helper.c 的 drm_fb_helper_damage_range 和 drm_fb_helper_damage_work |
| 扫描输出 | 合成成功后 recordFrame 把命中和本次呈现关联。设备写成功与肉眼可见分开核实 | drivers/gpu/drm/virtio/virtgpu_plane.c 的 virtio_gpu_primary_plane_update、virtio_gpu_update_dumb_bo、virtio_gpu_resource_flush 是排查传输和刷新的入口 |

## 复现和验收

**串口检查。** 预览机运行时用 `python3 -B tools/utm-orbit.py W --preview console 'ai canvas inspect'`。本次实测 display_ready 为 true，scene_rev 和 display_revision 均为 0，ai_nodes 为空。表面由 Orbit 单独合成，场景树为空时仍可看到网页。用 `ai status` 确认 cloud=off、key=missing、turns=0。串口没有 `ai canvas discover` 子命令，实测返回 `CP failure`。工作区字段由 [0.2 来宾测试](../../tools/test-canvas02.py) 在模型工具回执中单独核对。

在项目根目录执行。打包只在独立预览机未创建或已正常关机时进行。

```sh
make orbit-build
make test
make test-render test-protocol test-cloud test-canvas02 test-assist
make test-orbit test-orbit-extra test-orbit-web test-orbit-intent
make utm-canvas-preview
```

- 宿主覆盖 8、8.5、16 px/VU，使用真实下层图元验证透色、圆角穿透、顶部动作、发送与停止、吸附和贴底。原来高 64 VU 的测试窗口位于 y=24 时越过旧下沿。新版能容纳它，旧拒绝断言首次失败。已改为同时验证 y=36 贴底提交和 y=37 越界 1 VU 拒绝，重跑通过。
- QEMU 临时盘验证串口重启、历史工作台、模拟 HTTPS、输入伸缩与取消、0.2 时钟开关和拖动、Prefab 恢复、Orbit 收起后保留 JS 状态、窗口缩放、故障和浏览会话。最终测试均通过。日志在 build/logs 下的 canvas-overlay-test.log、canvas-overlay-final.log 和 canvas-overlay-orbit.log。
- 用 UTM 打开 `out/AIOS-OrbitCanvasPreview.utm`。按 F2，点击浮球输入后取消，再点顶栏 Orbit 恢复。打开 kernel.org，点方框最大化。点击帮助和 Esc。按 Ctrl+L 打开上述文档，把焦点交回顶栏，重复截图实验。系统顶栏与应用自己的地址栏分属两层。预览机没有推理凭据端口，不替换已有 A/B/C 或公网来宾。
