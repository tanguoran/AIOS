# 18　从一句话到可操作的画布

## 问时间与展示时间

旧版在空白来宾收到 `show me the time` 时，真实模型只调了 `system_time`。串口确认东京时间已经返回，右上角的帧缓冲却没有变化。离线规则也会被 `time` 的子串匹配截走。排查时把三件事分开看。

| 观察点 | 能证明什么 |
| --- | --- |
| `[system_time ok]` | 模型获得了来宾时钟的当前值，场景没有因此变化 |
| `[canvas_inspect ok]` 后有 `[canvas_apply committed]` | 本地接受了一次场景变更。已有相同视图时可能是 `unchanged` |
| 右上角出现走时的卡，或点击比较卡后正文变化 | 来宾将变更画到了屏幕，用户可以操作它 |

当前时钟绑定东京时间，显示时钟本身不会设置闹钟。`what time is it` 只需要报时。离线 `askLocal` 独立处理有限的时间表达，不能据此宣称模型做出了工具决策。

## 一轮请求怎样决定是否绘制

1. [Session](../../src/protocol_main.cpp) 接收图形小球输入。第一串口的 `ask` 经本地 `SOCK_SEQPACKET` 进入同一个 [Conversation::command](../../src/conversation.cpp)。会话的主线程持有画布、输入状态和用户授权。
2. [presentation](../../src/ai_tools.cpp) 用当轮问题和本地状态确定表达偏好。通用提示要求展示、比较、诊断、分步理解和推演优先考虑可操作视图。少量中英文线索还会为漏画预留一次复核。线索不是完整的自然语言分类器，模型仍能对其他问法主动选用工具。
3. `IInferenceBackend` 工作线程接收流式增量。主线程在 `pthread_join` 后读取完整工具调用。`dispatchCalls` 逐一解析并校验，检查当前轮次、捕获、覆盖、版本和所有权。只有可用的场景事务才能修改视图。详见[原子操作清单](../canvas-protocol.md#当前已实现的-ui-原子操作)。
4. 需要优先展示时，暂存可能漏画的初稿。若仅得到文字且适合复核，`review` 在同一轮增加一次明确标记的本地提示，请模型重新判断。模型可以检查、提交，或保留文字。不会把模型没有提出的请求记成工具调用。已尝试提交、拒绝、停用绘制、拖动中、版本变化或预算不足均不发起这次复核。
5. 复核不重置整轮 120 秒期限。新版已取消累计请求与工具次数上限，见[第 22 章](22-tool-chain.md)。它可能需要多次 HTTPS 往返。撤掉一次性状态授权，不携带 `system_status`。复核提示、初稿和工具结果不进入下一轮短历史。复核失败且还没有新内容、未变更场景时，可显示原回答和错误。取消、超出整轮时限或撤销授权后不再补发初稿。

**用户控制**　`V` 切换仅文字。明确识别为仅文字的请求也不提供绘图工具，本地拒绝意外提交，检查结果隐藏布局。`C` 清空未固定视图并暂停自动辅助。新的明确展示时间请求可以单独恢复时钟，不改变其他视图的权限。点「允许辅助绘图」或在第一串口输入 `ai visuals on` 恢复。Cloud 不提供历史相机工作台的样例数据、左下角快捷入口或 `R` 恢复操作。

## 点一次标签，数据去了哪里

[Workbench::showExplorer](../../src/protocol_scenes.cpp) 把模型给出的标题和 2 至 4 项文字组成一个本地窗口。初始矩形为 (8, 15, 96, 39) VU。若空间冲突就拒绝覆盖。相同内容重复提交保留选项。内容更新在原位置替换子节点并保留窗口 ID。选项和正文只保存在临时视图中，关闭后不产生持久对象。检查接口只提供零起始的选中下标和占位，不回传正文。

```text
evdev → Display::next → Session::release → UI::hit
  → dispatch("browse1") → Workbench::selectExplorer(1)
  → patch(旧正文, visible=false) + patch(新正文, visible=true)
  → Runtime::apply → UI::element → Display::present → /dev/fb0
```

两次 `patch` 在同一个批次生效。图形进程本地更新选中颜色和正文，不经过推理线程或 Core 写入。普通模型操作没有 `visible` 或任意动作绑定权限。`UI::physical` 只在本地把 VU 投影为像素，字形使用实际 advance 排版。拖动仍按 3 VU 吸附。

**Linux 6.18.7 调试入口**　[显示与输入](../../src/display.cpp) 在 `poll(2)` 后 `read(2)` 输入事件，可跟 `drivers/input/evdev.c` 的 `evdev_read`。检查按下、释放时命中的 owner 和 action 是否一致。提交后检查 `view.revision` 和两个正文节点，再跟 `pwrite(2)`、`fs/read_write.c:ksys_pwrite64`、`drivers/video/fbdev/core/fb_chrdev.c:fb_write` 以及 `drivers/gpu/drm/drm_fb_helper.c`。最后在 UTM 窗口看实际画面。串口与线程细节见[第 17 章](17-ai-shell.md)。

## 可复现实验

- `make test-host` 检查原句、否定语、仅文字、时区误匹配、重复及过期提交、标签数据校验和权限。`make test-render` 检查两个倍率的空白首页、热点、四个标签、拖动和关闭。
- `make test-cloud` 使用临时盘和模拟 HTTPS。服务故意只给出读时结果以测试复核，另以 503 验证初稿回退。尝试在仅文字时强行提交时，应得到 `suppressed`。切换标签再切回，正文区像素应逐字节恢复，服务请求数量不增加。
- `make test-live` 使用真实凭据，可能计费。以 `show me the time` 和 `compare Linux pipes and shared memory for local IPC` 验证模型选择。测试检查回执与帧缓冲，用虚拟平板点击第二项，检查正文改变且时钟仍在。真实输出有变化，不能把一次成功当成对所有提问的保证。
- 在 UTM **AIOS Cloud** 中，用 `/` 和回车验证实际输入。若看到「本地规则」，先在 Mac 项目目录执行 `make connect`。若只有文字，检查是否处在仅文字模式、是否清空过、目标区域是否被其他视图占用，再在第一串口用 `ask` 看工具回执。
