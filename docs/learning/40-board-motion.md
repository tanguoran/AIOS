# 40　白板展开与收回，Orbit 直接关闭

2026-12-22。点 Orbit 标题栏的 ×，或向模型说 `close orbit`，都会直接结束临时会话。历史、草稿和未提交的网页输入随会话清除。原窗口左上角留下可拖动的空地址框。再次提交网址会打开新会话，沿用控件布局。未绑定布局时使用日常版。希望保留网页时点减号即可。

## 从网格点展开

[白板合成器](../../src/board_motion.hpp)使用与拖动吸附相同的点阵。横坐标从 2 VU 开始，纵坐标从顶栏底部的 6 VU 开始，间隔 3 VU。取每个视图左上角最近的点作为锚点。靠边窗口以实际边界结束，逻辑位置不因动效而改变。移动后关闭会从当前位置收回。

![同一时钟的展开、静止和收回六个阶段](evidence/40-frames.png)

图中六帧由[宿主测试](../../tools/test-board-motion.cpp)在固定时间点运行实际 C++ 渲染器得到。上排为空白和展开 50 毫秒，中排为 90 和 320 毫秒，下排为收回 110 和 180 毫秒。时钟样例的时间固定，便于逐像素比较。

| 阶段 | 目标时长 | 呈现方式 |
| --- | --- | --- |
| 创建卡片、还原窗口 | 320 毫秒 | 从一个点加速展开，接近目标边界时平缓停下。圆角和阴影跟随当前外框 |
| 关闭卡片、最小化窗口 | 215 毫秒 | 沿原路径收回，末段为返回网格点留出时间 |
| Orbit 与小地址框交接 | 约 305 毫秒 | 旧视图开始收回 100 毫秒后，新视图用 205 毫秒展开。实际结束会话所需时间另计 |

展开使用临界阻尼的阶跃响应 `f(t) = [1 - (1 + 8t) exp(-8t)] / [1 - 9 exp(-8)]`。输入 `t` 是 0 到 1 的归一化时间。收回按 `1 - t(1.55 - 0.55t)` 反向采样。运动期间，文字和页面始终使用原生像素坐标。右侧和下方移动边缘最多用 2.4 VU 的渐变显现内容。最终帧重新直接绘制，避免累计模糊或出现残影。

## 从输入到回执

1. 鼠标和系统工具共用 [Host::manageWindow](../../orbit/host.cpp)。`canvas_window` 接收应用引用与 `action=close`，`canvas_dismiss` 也可单独接收应用引用。两者均直接执行。卡片仍能批量关闭，与应用混在一批会收到 `separate_window_action`。见[当前系统工具目录](evidence/40-system-capabilities.json)。
2. 宿主请求客户端退出并跟踪连接，嵌入式控件通过桥接层结束原会话。最小化只切换可见性。会话仍在释放时外框为 `pending`。若客户端没有正常退出，系统不会把动画完成当作关闭成功。
3. [UI::draw](../../src/protocol_ui.cpp)按根节点身份和创建代次识别对象。应用外框和小地址框分别有独立身份。修改文字、刷新时钟、调整大小和拖动不重播出入场。系统顶栏、输入球、回答、菜单和光标在白板之上单独绘制。
4. 动画层保存的是进程内的可见区域像素。它不拥有可执行的控件或应用权限，也不进入模型上下文、对象盘和日志。按堆叠顺序绘制离场对象，遮挡它的前景窗口仍保持在上方。当前可见对象的缓存按两屏像素分配预算，前景优先。超额的底层视图、首屏、模态界面、拖动预览与试绘使用直接绘制。过渡期另有短时离场图层和背景缓冲。
5. [Session::run 和 paint](../../src/protocol_main.cpp)基于单调时钟调度。仅在动画活动时将下一次唤醒目标设为 16 毫秒。慢帧按已过时间前进，静止时恢复事件驱动。点击已显现的区域会先落到完整帧再分派。未显现区域及正在离场的对象拦截点击，避免误触后方窗口。写帧失败时丢弃动画，正常重绘后再启用交互。
6. 只有稳定画面写入成功才提交命中区、应用缓冲区确认与白板证据。[Conversation::settleWindow](../../src/conversation.cpp)核对新帧和窗口状态，再把结果交还模型。淡出中的旧画面没有权限，也不能把已关闭的对象重新放入工具目录。

## 验收与复现

Windows 原生 Zig 和 QEMU。独立临时盘，基础版及 Orbit 镜像按 x86-64 和 ARM64 分开构建。双击 `AIOS.cmd` 进入日常版本。以下离线检查在项目根目录执行。

```powershell
.\AIOS.cmd build all
.\AIOS.cmd orbit-build all
.\AIOS.cmd test all
.\AIOS.cmd test-mcp all
.\.cache\win\python\python.exe -B -X utf8 tools/cross/motion_test.py x86_64
.\.cache\win\python\python.exe -B -X utf8 tools/cross/motion_test.py aarch64
.\.cache\win\python\python.exe -B -X utf8 tools/cross/orbit_test.py all
```

- 宿主 `test-board-motion` 用确定的时钟检查堆叠、反向播放、打断、写帧失败、边缘点击和稳定画面完全一致。`test-protocol-render` 覆盖工具栏、交互和多种宽高比。Windows 使用 Zig C++17 并显式启用断言。Mac 可用 `make test-render`。
- [虚拟机像素采样](../../tools/cross/motion_test.py)在 1280×800 的离线 A 模式用 QMP 从左到右及从上到下各测 36 个位置。x86-64 与 ARM64 均观察到卡片创建、悬停关闭、应用最小化和恢复的中间帧。顶栏品牌区域不动，结束时检查像素、白板内容和导航计数。采样能证明运动方向及最终状态，无法证明固定帧率。
- [窗口回归](../../tools/cross/window_access.py)在 WA 测可见窗口关闭，在 WB 测先最小化再关闭。两种架构的模拟服务和键鼠回归均通过。x86-64 离线 A 在 1920×1080 验证卡片展开时拖动、关闭、会话资源清零和新会话重开。完整工具回归在最后一轮移动边缘渐变调整前执行，调整后另跑双架构像素采样、键鼠、x86-64 WA 和 ARM64 WB 窗口专项，均通过。
- 两种架构的基础版和离线 Orbit C 均通过。在 C 模式用真实 WebKit 访问受控测试页，点 × 直接关闭，确认进程和文件描述符归零，重新输入网址检查新会话，再次关闭。
- 最终镜像为 x86-64 Orbit `7362b5404e85`、ARM64 Orbit `f2a4450dd502`。对应基础版为 `11b87b3b59f3` 和 `7090d400432b`。没有运行 Mac UTM。

### 真实模型实测

独立的 x86-64 WA 临时来宾使用 1920×1080。向 DeepSeek 提交 `close orbit` 和合成白板。[操作前](evidence/40-before.png)有空白 Orbit 与麻婆豆腐食谱，[操作后](evidence/40-closed.png)小地址框留在原处，食谱未变。没有点击确认。两次模型请求、一次工具调用、一次提交，`window_op=close window_result=committed window_state=collapsed`。测试后凭据和会话历史清除，临时机正常关机。ARM64 使用模拟服务。

## 调试入口

先查 `ai canvas inspect` 中的 `display_ready` 和 `display_revision`，再用 `ai orbit status` 核对会话及业务计数。`ai status` 中的 `window_result` 说明模型实际收到的窗口操作结果。动画途中显示证据待更新属于正常状态。

Linux 6.18 中，输入沿 `drivers/input/evdev.c` 的 `evdev_read` 到达 [Display::next](../../src/display.cpp)。轮询等待走 `fs/select.c` 的 `do_sys_poll`。软件帧缓冲写入可查看 `drivers/video/fbdev/core/fb_chrdev.c` 的 `fb_write`。来宾完成写入与宿主最终显示是两个不同的时间点。
