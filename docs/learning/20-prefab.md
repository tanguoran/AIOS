# 20　Prefab 的实例隔离、保存与冷启动重绑

同一份预制件放进两个窗口。在第一个窗口关闭秒针时，第二个窗口为什么还能继续走？关键在于存放数据的位置。目录保存一份不可修改的声明，实例树分别保存本次运行中的值，渲染器每帧读取当前实例。

先读[第三方软件开发框架](../application-framework.md)和[图元与预制件契约](../canvas-protocol-0.2.md)。[宿主测试](../../tools/test-prefab.cpp)用内存中的声明验证展开和跨 App 依赖。[QEMU 冷启动实验](../../tools/test-prefab-boot.py)在来宾内走真实的 Shell、Runtime、Core 和 ext4 数据盘，验证保存定义后可以换一份数据重新实例化。两项实验都无需安装第三方进程。

## 1　声明、展开、发布

| 时机 | 源码入口 | 负责什么 |
| --- | --- | --- |
| 收到绘制申请 | [ai_tools.cpp](../../src/ai_tools.cpp) 中的 `execute`、`batch` | 核对目录、场景和视口修订，复制出本批候选目录 |
| 登记 | [prefab.hpp](../../src/prefab.hpp) 中的 `Prefabs::define`、`add`、`scan` | 检查命名、参数、端口、依赖和作用域。缺依赖、前向引用、成环或声明冲突时不改原目录 |
| 实例化 | `Prefabs::expand`、`Expansion::expand`、`materialize` | 从声明复制节点，用实例参数替代占位符，把公开输入、事件与槽接到内部子树 |
| 编译 | `parseNode` 和 [composition.hpp](../../src/composition.hpp) | 将普通节点和展开后的节点送入同一套类型、图元、事件、状态校验。给私有后代设置 `internal` |
| 发布 | [protocol.cpp](../../src/protocol.cpp) 中的 `Runtime::apply`，随后返回 `batch` | 候选树再过布局、遮挡和所有权检查，成功时一起发布场景与新目录。失败时旧实例和目录不变 |

在提交前发现或声明一个开关，不会触发事件，也不会得到修改任何系统设置的权限。每批最多两个临时定义，单个目录最多 32 份定义，依赖最多四层。展开前后都有预算检查，最后仍按运行时限制计算完整场景。用一个极短的节点反复引用同一个模板，也会消耗每份展开内容的预算。

`canvas_inspect` 对实例只显示公开节点、边界和引用。模型无法凭猜测的内部 ID 改动后代。发现目录也不会返回模板内部树、消息内容或字符串默认值。调用方仍须限制目录属于哪个任务，以及哪些公开名称可以发往模型。

## 2　跟踪两条状态路径

**私有状态。** 在测试的 `isolation()` 中，外层容器声明 `on=false`，两个 `local/Pair` 实例各自声明 `on=true`。展开器按作用域重命名内部变量，例如 `_pf1`、`_pf2`，并同步改写对应的 `state.on` 与事件目标。随后编译器再加入本次请求和节点序号。这个双重区分避免了两个实例互相覆盖，也避免了内部变量与父容器同名时误写外层。

**受控共享。** 在 `ports()` 中，外层窗口拥有 `flag`。定义没有直接访问它的权利，调用方在实例边界同时提供读取来源与写回路径。

| 字段 | 定义或实例中的内容 | 用途 |
| --- | --- | --- |
| `props` | `caption` 声明为 `string`，实例传入 `Seconds` | 用 `{"prop":"caption"}` 替代控件的文字。参数只替代值，不能拼接执行代码 |
| `inputs` | 对外声明 `checked` 为 `bool`，内部 `value` 引用 `{"input":"checked"}` | 实例通过 `bindings.checked` 引用 `state.flag` |
| `events` | 内部 `changeRequested` 转发为 `{"event":"changed"}` | 实例把 `changed` 映射到 `route=local`、`target=flag`、`map=value` |
| `slots` | `footer` 要求一个 `button` | 调用方插入复位按钮，其事件目标仍属于调用方。缺失或换成任意容器都会被拒绝 |

[上一章](19-canvas-composition.md)的两条时钟路径正好对应这两种方式。QEMU 模拟 HTTPS 的[测试输入](../../tools/analog.json)让 `local/Dial` 私有的开关和秒针直接共享 `showSeconds`。UTM 的[组合脚本](../../tools/compose-dial.py)把状态放在普通窗口 `workspace` 上，只有 `local/Toggle` 是预制件。它用 `enabled` 读入 `state.showSeconds`，用 `changed` 写回。两者都通过 `mark/second/visible` 改变可见性，秒针角度由时间独立驱动。重新打开时应立即看到当前角度，无需补走隐藏期间的秒数。

## 3　从真实点击追到像素

定义目录、参数代入和状态写入都是用户态 C++ 操作，没有专用的 Prefab 系统调用。Linux 6.18.7 的相关边界在输入和显示两端。

1. 输入设备的事件由 `drivers/input/evdev.c` 中的 `evdev_read` 交给 [Display::State::readDevice](../../src/display.cpp)。用户进程用 `poll` 等待、用 `read` 读取一批输入。
2. [Session::release](../../src/protocol_main.cpp) 复核按下与释放的目标和修订。[UI::activate](../../src/protocol_ui.cpp) 检查当前命中表，再调用 `Workbench::localEvent`、`Runtime::localEvent`。后者确保状态所有者是目标的祖先，按声明执行赋值、切换或复位。工作台更新快照，局部值变化不增加公开场景修订。
3. 再次绘制时，`UI::control` 和图元渲染路径从绑定获取新值。对帧缓冲区的 `pwrite` 经 `fs/read_write.c` 的 `ksys_pwrite64`、`vfs_write` 处理。继续查 `drivers/gpu/drm/drm_fb_helper.c` 的 `drm_fb_helper_damage_range` 以及 [VirtIO GPU 刷新路径](10-living-canvas.md)。用户态赋值成功、命中表生效和屏幕真正更新，应分别观察。

## 4　跨来源组合与重新绑定

`providers()` 用宿主内存中的声明模拟两个提供方。测试由本地代码指定 `app/bubble`、`app/timeline`，使用 `install` 注册精确版本。模型只能用 `define` 增加 `local/` 定义，不能自报一个系统或 App 身份。提供方字符串本身没有认证能力，将来需要由 Core 确认真实身份与授权范围。

测试用 `local/Meeting` 并排组合消息和日期。使用 `exportUser` 从已用过的定义制作结构包，显式提供新的名称与版本。导出不读取显示实例。测试中的联系人、传入的消息、字符串默认值、静态文案和旧节点别名都不能出现在序列化结果里。文字变成必填参数，动态时钟源变成待重绑的数据槽。含其他任务内定义引用的模板暂时拒绝导出。

用新目录读回这份 JSON。缺少 Timeline 或只装了另一个版本时，按精确依赖拒绝。装回指定版本后，`restoreUser` 导入结构，仍须重新传入第二个联系人的合成数据。这里用新目录模拟切换会话，未验证真实 App 的安装、撤权和业务订阅。

## 5　本地确认与 Core 存盘

绘制权限和保存权限分开。模型可请求在本次会话里定义组件。预览、确认和恢复由[本地终端命令](../../src/conversation.cpp)处理，不在模型工具列表中。下面的命令摘自冷启动实验，假定该次会话已有临时定义 `local/Toggle`。

```text
ai canvas preview local/Toggle Saved
ai canvas page 0
ai canvas confirm Saved
```

1. `Conversation::canvasCommand` 调用 `Prefabs::exportUser` 生成版本 `1.0.0` 的结构包。最多暂存 16 KiB，同时记录目标名、场景修订和单调时钟计算的 60 秒期限。此时没有落盘。
2. `page` 按 UTF-8 边界分页，每页最多 800 字节。逐页检查到 `CP end`，留意布局、常量、初始值和待重绑字段。代码要求先生成预览并显式确认，不强制逐页阅读。
3. `confirm` 只接受尚未过期、同名且场景修订未变的预览。通过后由 [CoreClient::savePrefab](../../src/canvas_core.hpp) 发起一次 `canvas.prefab.save`。调用返回时清空待确认数据。无预览时直接确认得到 `CP failure`，Core 写入失败则返回 `CP save failed`。

**两个本地连接如何识别调用者**

| 连接 | 校验位置 |
| --- | --- |
| Shell → `/run/aios-questions.sock` → Runtime | [Questions::pollOne](../../src/canvas_questions.hpp) 从 `SO_PEERCRED` 读取对端 PID 和 UID，用 `SO_PEERPIDFD` 与 `poll` 核对其存活。经 `session.check_shell` 请求 [Core](../../src/core.cpp) 校验来宾 Shell 的可执行文件、父进程和降权情况 |
| Runtime → `/run/aios.sock` → Core | [服务端](../../src/server.cpp)核对来宾、UID 1000、存活的 `/usr/bin/aios-protocol` 对端。保存和加载均要求 `Access::guest_runtime`。客户端也检查服务端 UID 为 0 |

[Core](../../src/core.hpp)把模板存储与普通对象分开。`canvas.prefab.save` 和 `canvas.prefab.load` 取已验证的 `peer.uid` 与名称作为键。当前来宾固定使用 UID 1000，导入命名空间为 `user/u1000`。Core 校验名称、大小和单行文本边界，模板内容和依赖由 Runtime 在导出和导入时检查。

[Store::put](../../src/store.cpp) 在 `/data/objects/prefabs` 下查重，目录锁与串行分发保护检查和写入。已有同名记录会返回 `conflict`。新建时通过 `openat` 独占创建 `.pending`，循环 `write` 后 `fsync` 文件、关闭、`renameat` 到最终名称，再 `fsync` 目录。最后一步失败时，记录可能已经可见但持久性尚未确认。此时先检查能否读回，避免把写入失败等同于目录里一定没有文件。

Linux 6.18.7 中，连接建立可从 `net/unix/af_unix.c` 的 `unix_stream_connect` 跟起，凭据与进程描述符分支在 `net/core/sock.c` 的 `sk_getsockopt`。落盘可沿 `fs/sync.c` 的 `do_fsync` 和 `fs/namei.c` 的 `do_renameat2` 查看。继续追到块设备见[本地 IPC](06-ipc.md)、[对象存储](07-objects.md)和[ext4 写入实验](09-virtio-ext4.md)。

## 6　两次启动，验证恢复后还能点击

在项目根目录执行 `make test-canvas02`。第一项运行模拟 HTTPS 指针时钟，第二项运行 [test-prefab-boot.py](../../tools/test-prefab-boot.py)。镜像已构建时也可单独执行 `python3 tools/test-prefab-boot.py`。后者让 QEMU 两次启动使用同一个临时 `objects.img`，检查镜像文件的 inode 未变，两次都要求 `cloud=off key=missing`。这块临时盘与 UTM 测试包的对象盘分离。

这里的 `local/Toggle` 是独立的实验定义，名称只在当前会话有效。它包含窗口和开关，窗口自带 `flag=true`。与 UTM 表盘中的开关对照，可以观察状态所有者改变后，导出包需要重新绑定哪些内容。

| 阶段 | 操作与可观察结果 |
| --- | --- |
| 首次启动 | 创建实例，点击关掉开关。直接确认被拒绝。预览时原控件名 `TransientName` 和文字 `First caption` 消失，文字位置变成 `{"prop":"caption1"}`，参数类型为 `string`。确认得到 `CP saved`，再次预览并同名确认得到 `CP save failed`。正常关机 |
| 冷启动 | 初始场景为空，目录修订为 1。`ai canvas restore Saved` 读回结构包，验证名称、规范化结果与依赖后，登记 `user/u1000/Saved@1.0.0`。目录修订升至 2，场景修订仍为 0 |
| 重新实例化 | 首次省略 `caption1`，得到 `type_mismatch`，场景保持为空。再次创建时传入 `New label after restart`，文字区域发生变化。新开关从定义的初始值开启，点击后能再次关闭 |

这里用两帧的像素来检查交互。1280 × 800 来宾中，开关左侧采样点为 `(14 × 8, 23 × 8) = (112, 184)`。开启时该点露出蓝色轨道 `#315eee`，关闭时该点被白色滑块覆盖。脚本移开指针后分别取帧，还比较两次启动时的文字区域。这样可以同时验证旧实例的关闭状态没有写入定义、新文字已绘制、本地事件路径恢复可用。

排查时对照 `build/logs/prefab-save-serial.log`、`build/logs/prefab-restore-serial.log` 和 `build/logs/canvas-prefab-{save,restore}-{on,off}.png`。若只见 `CP restored`，先看是否已发送新的 `create` 并补齐必填参数。若已有 `CP local event` 却没有像素变化，检查实例作用域、输入绑定和命中位置。

## 7　宿主断点调试

`make test-composition` 包含目录测试。单独检查目录时，可以在项目根目录用以下命令生成便于断点调试的宿主程序。

```sh
mkdir -p out/host
c++ -std=c++17 -Wall -Wextra -Wpedantic -O0 -g -fno-exceptions -fno-rtti \
    -I.cache/json/include -Isrc tools/test-prefab.cpp -o out/host/test-prefab-debug
out/host/test-prefab-debug
lldb out/host/test-prefab-debug
```

在 LLDB 中用 `breakpoint set -r 'cp::Prefabs::Expansion::materialize'` 观察状态改名，用 `breakpoint set -r 'cp::Prefabs::fail'` 停在故意触发的拒绝路径。看 `dependencyLimits()` 中第二个定义缺依赖时的 `candidate` 和 `entries`，确认失败未留下第一个定义。再看 24 份模板各含 24 个子项时如何触发 `limit_exceeded`。宿主目录测试已在 macOS ARM64 上用 Clang 运行，并用 AddressSanitizer 与 UndefinedBehaviorSanitizer 复查。图形、联网和 UTM 验收单列在[研发记录](../progress.md)。
