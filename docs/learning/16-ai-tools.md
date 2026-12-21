# 16 · 从模型工具调用到本地画布

一个模型请求可以包含多次工具调用。每次调用都要独立校验，一次 `canvas_apply` 里的多个操作才是一个原子批次。先读[推理接口](15-inference.md)和[协议运行时](11-canvas-protocol.md)。

## 数据怎么走

1. [工具适配层](../../src/ai_tools.cpp) 的 `ai::tools()` 描述参数，`ai::systemPrompt()` 提示模型何时画图、何时只回答。提示词不能授予权限。
2. [会话层](../../src/conversation.cpp) 的 `Conversation::dispatchCalls` 在主循环处理完整的工具调用。它检查取消状态、当前任务和[单轮期限](22-tool-chain.md)，把参数解析成 JSON 对象，交给 `ai::execute`。流式片段不能直接改树。
3. 适配层检查工具名、字段白名单、整数范围、文本和当前视图权限，把通用操作转换成 `cp::Request`。请求编号、回合号和辅助绘制标志由本地填写。工作台持有运行时、视图快照和可编辑根节点 ID。
4. 通用批次先在运行时副本上执行布局，再用实际边界检查遮挡、深度和总节点数。全部通过才替换工作台的树、快照和根节点清单。失败时原树保持不变。会话层以原 `tool_call_id` 回传结果。

| 工具 | 可见信息和效果 |
| --- | --- |
| `system_time {}` | 读取工作台提供的东京时间。模型不能指定命令或时区文件。 |
| `canvas_discover {}` | 查询可用节点、样式、操作、预设、版本与工作区。 |
| `canvas_inspect {}` | 可绘制时返回可编辑节点的 ID、父 ID、类型和边界，以及其他卡片的占位、固定状态和选项下标。省略正文、对象值、闹钟设置和动作绑定。仅文字时不返回布局。 |
| `canvas_apply` | 必须携带场景和视口版本。每次选择 `ops` 或 `preset` 之一。 |

会话层另行处理 `system_status`。用户一次授权最多允许下一问读取一次存储可用性。它不开放对象内容。绘制时钟也不会写入闹钟，真实修改仍走[本地确认与 Core 权限链](12-clock-core.md)。

## 实验一 · 画两行文字

先调 `canvas_inspect`。假设空白场景的 `scene_rev` 为 0、`viewport_rev` 为 1，将前者填到 `base_rev`，向 `canvas_apply` 传入下列参数。

```json
{
  "base_rev": 0, "viewport_rev": 1,
  "ops": [{
    "kind": "create",
    "node": {
      "name": "note", "type": "column",
      "x": 8, "y": 15, "w": 64, "h": 18, "pad": 2, "gap": 1,
      "children": [
        {"name": "caption", "type": "title", "text": "AIOS", "w": -1, "h": 5},
        {"type": "label", "text": "Hello", "w": -1, "h": 4}
      ]
    }
  }]
}
```

`title` 和 `label` 都转成运行时的 `text`，样式分别为 `heading` 和 `label`。列布局自动定位子节点，宽度 `-1` 填充可用空间。标题左上角为 (10, 17) VU，正文从 y = 23 开始。正文要分行就创建多个节点，每行最多 160 字节合法 UTF-8，禁止控制字符。容器可用 `row`、`column`、`group`、`window`，分隔线用 `rule`。

提交后从 `created.note` 和 `created.caption` 取得稳定 ID。用新版本发起同一批次的 `patch` 和 `move`，把标题改为“你好”，把整张卡移至 (23, 39)。再把目标 y 改为 9 并同时改标题，检查 `layout_unsatisfied` 和旧标题是否保留。旧版本重放应返回 `stale_scene`。需要移除时用 `remove` 指定 ID。

- 每批最多 8 项操作，通用 AI 子树合计最多 24 个节点，深度最多 4 层。顶层卡片至少 8 × 4 VU，位于宽 160 VU、12 ≤ y < 86 的工作区内，且不能覆盖其他卡片。
- 只有工作台登记的未固定 AI 根节点及其后代可编辑。不能用名字猜测权限，也不能把本地节点移入 AI 子树。请求无法注入数据源、动作、任意命令或全局清屏。
- 拖动时返回 `busy`。安静模式、已关闭辅助或遮挡可能返回 `suppressed`。过期视口返回 `stale_viewport`。遇到这些情况应保留用户现场，避免反复提交。

## 实验二 · 可切换的比较卡

换到空白场景，沿用上面的两个版本字段，向 `canvas_apply` 传入以下参数。

```json
{
  "base_rev": 0, "viewport_rev": 1,
  "preset": "explorer", "title": "同机进程如何传数据",
  "items": [
    {"label": "管道", "detail": "按字节流读写，适用于把前一进程的输出接入后一进程的输入。"},
    {"label": "共享内存", "detail": "多个进程映射同一批页，需要另外协调谁能读写。"}
  ]
}
```

标题最多 60 字节，2 至 4 项的标签各不超过 18 字节且互不重复，正文每项最多 180 字节。均为单行 UTF-8。模型只提供内容，本地创建按钮、绑定与正文。点第二个标签，核对 `explorer_index=1`，正文切换不产生新推理。可用的另一种组合是 `"preset":"clock"`。旧相机三种示例预设已从 Cloud 工具定义、发现与执行层中移除。参见[当前已实现的 UI 原子操作](../canvas-protocol.md#当前已实现的-ui-原子操作)和[主动绘制](18-proactive-canvas.md)。

## 测试与调试入口

准备好项目固定版本的 JSON 头文件后，在项目根目录运行[宿主测试](../../tools/test-ai-tools.cpp)。

```sh
test_dir=$(mktemp -d)
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -fno-exceptions -fno-rtti \
  -I.cache/json/include -Isrc src/ai_tools.cpp src/protocol.cpp \
  src/protocol_scenes.cpp tools/test-ai-tools.cpp -o "$test_dir/test-ai"
"$test_dir/test-ai"
```

在 `ai::execute` 和 `cp::Runtime::apply` 断点核对版本、所有权及布局结果。这段进程内转换无需专用系统调用。`committed` 只确认场景已提交。要确认可见像素，沿[工作台绘制链](13-protocol-workbench.md)查看光栅缓冲和 `Display::State::draw` 向 `/dev/fb0` 发出的 `pwrite`。Linux 6.18.7 可从 `fs/read_write.c` 的 `ksys_pwrite64` 跟入 `drivers/video/fbdev/core/fb_chrdev.c` 的 `fb_write`，再检查 DRM 刷新。宿主工具测试不验证云端模型、网络和来宾屏幕。
