# 在 Mac 上用 JSON 实验 Canvas Protocol 0.1

这个命令行工具把一次模型工具调用简化为一行 JSON。每次启动都会创建一个空场景。可以检查节点、布局和提交结果，关闭进程后场景消失。

**实验边界**　[适配器](../../src/protocol_cli.mm) 和来宾使用同一份 [C++ Runtime](../../src/protocol.cpp) 源码，各自持有独立的内存状态。这个程序没有渲染器，不接入模型、Core、虚拟机或网络，也不提供 MCP 服务。绑定只记录引用名称。即使创建了带闹钟动作的开关，系统设置也不会改变。

## 第一次实验

在项目根目录运行。需要 macOS 的 Clang 和 Foundation。第一条命令只构建并测试宿主工具。

```sh
make test-protocol-cli
out/host/protocol-cli <<'JSON'
{"tool":"canvas.discover"}
{"tool":"canvas.inspect"}
{"tool":"canvas.apply","request_id":1,"base_rev":0,"viewport_rev":1,"purpose":"显示东京时间","fallback":"东京，JST","ops":[{"kind":"create","target":0,"node":{"name":"card","type":"column","x":121,"y":3,"w":36,"h":20,"pad":2,"gap":1,"style":"sky","children":[{"name":"city","type":"text","w":-1,"h":3,"text":"东京","style":"caption"},{"name":"time","type":"text","w":-1,"h":6,"data":"time.jst","style":"clock"}]}}]}
{"tool":"canvas.inspect"}
JSON
```

命令行逐行输出 JSON。第一行列出当前组件、操作、样式、绑定白名单和限额。第二行应显示空根、场景修订 0 和视口修订 1。第三行是提交收据，例如本次实验得到的结果。

```json
{"created":{"card":1,"city":2,"time":3},"error":"","failed_op":-1,"replay":false,"request_id":1,"scene_rev":1,"status":"committed"}
```

在最后一行找到 `time` 节点。请求里的 `w=-1` 表示填充，而快照的 `bounds` 给出实际占用的绝对 VU 矩形。父列的起点是 (121, 3)，内边距为 2，城市文字高 3，间距为 1。因此时间文字从 (123, 9) 开始，宽 32，高 6。它的 `data` 是 `time.jst`，不会在终端自动走秒。

## 继续修改

直接启动 `out/host/protocol-cli`，逐行粘贴上面的 JSON 请求。**在同一进程内**继续提交下面两行，假设已从 `created.city` 读到 2。交互结束后在空行按 Ctrl+D。

```jsonl
{"tool":"canvas.apply","request_id":2,"base_rev":1,"viewport_rev":1,"purpose":"补充时区","fallback":"东京，JST","ops":[{"kind":"patch","target":2,"set":{"text":"东京 JST"}}]}
{"tool":"canvas.inspect"}
```

检查文本已更新，节点 ID 保持，场景修订升至 2。原样重复补充时区的请求，收据带 `replay=true`，修订不再增加。改用新请求号却保留旧的 `base_rev` 会收到 `stale_scene`。此时先检查最新场景，再决定是否需要更新。

## 请求约定

这个 JSON 外层仅供本地调试。三个入口为 `canvas.discover`、`canvas.inspect`、`canvas.apply`。前两个只接受 `tool`。写请求还要求正整数 `request_id`、`base_rev`、`viewport_rev`、`purpose`、`fallback` 和非空 `ops`。可选 `version` 默认取字符串 `"0.1"`。客户端分配递增请求号，重试时复用原号和原内容。

| 操作 kind | 与 kind 同级的字段 |
| --- | --- |
| create | `target` 是父节点 ID，0 为根。用 `node` 提交含 `type` 的节点，可带 `children` 子树。指定唯一的 `name` 后可以从 `created` 取得对应 ID |
| patch | `target` 和非空 `set`。允许修改 `x y w h text style visible` |
| move | `target`、新父节点 `parent`、相对位置 `x y` |
| bind | `target` 和至少一个获准的 `data` 或 `action` 名称 |
| unbind | `target`，解除该节点全部绑定 |
| remove | `target`，移除该节点及子树 |
| clear | 只写 `kind`，单独成批 |

创建节点时，布局字段 `x y w h pad gap` 与 `type` 同级，整数单位为 VU。可填 `text style visible data action`，布尔值需用 JSON 的 true 或 false。只允许引用此前已提交的 ID。不能传入节点 ID、计算后的矩形、固定标记、伪造的点击、用户身份或确认结果。

## 从输入定位失败

1. 标准输入按 LF 分帧，最后一条允许直接以 EOF 结束。输入采用 UTF-8，每行最多 65,536 字节。超长行会整行丢弃并返回 `limit_exceeded`，下一行仍可解析。用唯一字段名，重复 JSON 键遵循系统解析器行为，适配器不单独诊断。
2. Foundation 的 `NSJSONSerialization` 读取 JSON。适配器核对字段、类型、树深度与数量，整数 ID 上限为 2⁵³ − 1。格式错误返回 `invalid_json`，字段或类型不合要求返回 `invalid_request`。这些错误不会进入 Runtime。
3. `dispatch` 把通过校验的结构转为 [cp::Request](../../src/protocol.hpp)，在固定的第 1 轮和辅助呈现范围内调用 `Runtime::apply`。运行时再检查版本、修订、授权、布局与整体限额。运行时收据中的 `failed_op` 从 0 计数，-1 表示没有指定某条操作。拒绝时用 `canvas.inspect` 确认旧树没有部分更新。
4. [回归测试](../../tools/test-protocol-cli.py) 通过子进程管道操作实际工具。可对照 `test_rejections_are_atomic`，先更改标签，再在同一批次绑定未获准的关机动作。整批应被拒绝，前后两次检查的场景完全相同。
