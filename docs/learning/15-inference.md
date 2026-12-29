# 15　从 HTTPS 字节流到一条可用的模型回复

屏幕已经显示了几行文字，工具能否执行？此时只能确认收到了一些文字。要等传输完成、终止原因匹配、工具参数拼接和检查全部成功，再由本地调用方决定是否接受这次请求。

## 从接口追一轮对话

1. 调用方组织 [Request](../../src/inference.hpp)，显式给出允许发送的消息和工具定义。后端不遍历文件、对象库或场景树。调用方负责选择上下文、获取授权，并在切换服务地址时隔离旧凭据和历史。
2. [CloudAPIBackend::generate](../../src/inference.cpp) 校验配置和请求，向基础地址拼接 `/chat/completions`，发送流式 POST。配置默认使用 DeepSeek 的兼容入口。替换服务时要验证地址、模型、工具和 JSON 模式的兼容性。实现参考 [Chat Completions](https://api-docs.deepseek.com/api/create-chat-completion/)。
3. libcurl 在调用线程执行传输。写入回调只在 HTTP 200 时将生成响应交给 `Stream::feed`。`OnText` 同步接收可见文本增量，回调应尽快返回。图形线程可通过有界队列接收增量，按请求身份丢弃已取消任务的迟到内容。
4. 调用完成后先看 `Result.error`。成功时才可读取 `message`，其中工具调用仍属于外部输入。前端先核对当前轮次和交互状态，再交由[本地工具实现](../../src/ai_tools.cpp)校验操作名、参数和对象范围。后端不执行命令、不替用户确认。

## 为什么要分三次拼接

| 层次 | 缓冲和完成条件 |
| --- | --- |
| 网络字节 | libcurl 可以在 UTF-8 字符、转义符或 CRLF 中间切分回调。先按行积累字节，跨回调记住 CR，避免把后一段的 LF 当成第二个换行 |
| SSE 事件 | 连续 `data:` 行用换行连接，遇到空行才解析整个事件。忽略心跳注释。允许仅携带用量的空 `choices` 数组 |
| 助手消息 | 累积可见文字，按 `tool_calls[].index` 合并每个调用的 ID、函数名和参数。允许多个调用交错。只有出现匹配的 `stop` 或 `tool_calls` 结束原因及后续 `[DONE]`，传输也成功结束后，才生成最终消息 |

例如同一个索引先收到参数片段 `{"x":`，后收到 `42}`。单独解析任一片段都会失败。拼接后必须解析成 JSON 对象，调用 ID 不能重复，索引不能留空洞。结构化回答会设置 `response_format.type=json_object`，最终还在本地检查文本确实构成对象。语义和业务字段仍由调用方校验。

有些兼容服务要求在同一问题的工具往返中保留 `reasoning_content`，详见 [DeepSeek 工具调用与思考模式](https://api-docs.deepseek.com/guides/thinking_mode/)。后端只在含工具调用的助手消息中返回该字段，供调用方连同工具结果送回同一受信端点。它不经过文本回调。不要打印整份助手消息、记录原始响应或把这个字段存入长期记忆。

## 传输、安全边界和资源限制

### 谁能通过串口配置云端

来宾的 [Questions](../../src/canvas_questions.hpp) 从本地连接取得 `SO_PEERCRED`，只接受 UID 1000 的对端。为防止同 UID 的其他进程冒充 Shell，它还要在校验前后检查原连接的 `SO_PEERPIDFD`，并将内核提供的 PID 交给 [CoreClient::trustedShell](../../src/canvas_core.hpp)。这项检查不向云端发送数据。

[Core](../../src/core.cpp) 只允许来宾中已验证的 `aios-protocol` 调用 `session.check_shell <pid>`。它比较 `/proc/<pid>/exe` 与 root 持有、组和其他用户不可写的 `/usr/bin/aios-shell` 的设备号与 inode，再读 `/proc/<pid>/status`，确认父进程为 PID 1，实际、有效、保存和文件系统 UID/GID 均为 1000。仅精确收到 `OK 1` 才接受。校验失败、Core 不可用或超时均拒绝。此能力不向宿主客户端或普通 Shell 开放。

Linux 6.18.7 可对照 `fs/proc/base.c` 的 `proc_exe_link`、`task_dump_owner` 和 `fs/proc/array.c` 的 `task_state`。来宾 Shell 从 root 降权后，内核按当前转储策略把进程的 `status` 文件归属设为 root。Core 对已打开的文件执行 `fstat` 检查这一属性，可排除普通用户自行启动的 `--host` 实例。CoreClient 还通过 `SO_PEERCRED` 核对 Core 监听者的 UID 为 0。上述检查依赖受保护的程序文件和已知启动链，不能证明操作者本人同意上传某个对象，仍需独立授权。另见[闹钟的连接身份验证](12-clock-core.md)。

### 后端限制

- `probe` 使用独立的 GET `/models`，不发送凭据、模型名、对话和工具。HTTP 2xx 或 401 且 TLS 验证通过时，保留状态码并返回成功。401 只能证明到达了已验证的 HTTPS 对端，无法验证账号、额度或模型调用。
- 基础地址需要 HTTPS，可含端口和普通路径。拒绝 URL 用户信息、查询、片段和目录回退。地址格式检查无法判断服务是否值得信任。只应由用户配置端点，运行时凭据只放在生成请求头。禁用代理和重定向，保留证书链和主机名验证。隔离实验可用 `Config::caFile` 指定测试 CA，不能关闭验证。
- 请求正文最多 16 MiB，模型调用 HTTP 200 时的流式响应正文累计最多 64 MiB，探测与 HTTP 错误正文仍限 2 MiB，单个事件最多 512 KiB。可见文字最多 256 KiB，工具往返所需的内部推理字段最多 512 KiB。一次最多接收 8 个工具调用，每个参数串最多 64 KiB，同一响应合计最多 128 KiB。[第 24 章](24-stream-recovery.md)说明协议细分码和续问条件。解析前限制 JSON 嵌套深度，使用 `Json::parse(..., nullptr, false)` 并检查类型。关闭 C++ 异常后，错误类型的直接转换可能终止整个进程。
- 单个请求超时默认 180 秒。取消标志由调用方持有，至少存活到调用返回。传输进度回调和数据回调协作检查它。空闲时进度回调间隔可能接近 1 秒，见 [libcurl 进度回调](https://curl.se/libcurl/c/CURLOPT_XFERINFOFUNCTION.html)。多线程下开启 [NOSIGNAL](https://curl.se/libcurl/c/CURLOPT_NOSIGNAL.html)，DNS 超时支持依赖异步解析器。Buildroot 对带线程且未选 c-ares 的工具链启用线程解析。
- 错误只返回固定标识和可用的 HTTP 状态。`invalid_config`、`invalid_request` 检查本地配置和请求。`network`、`tls`、`http` 分别排查网络、证书和服务响应。`protocol` 涵盖无效事件、不完整流和字段越界，`limit` 表示正文超限。`cancelled` 或 `timeout` 之后丢弃未确认结果，不自动重放请求。远端仍可能已经处理或计费。

## Linux 6.18.7 调试入口

Buildroot 2026.02.3 的目标依赖为 libcurl 8.20.0、OpenSSL 3.6.2、ca-certificates 20260223 和 nlohmann/json 3.12.0。后者只在编译期提供头文件。追踪加密数据时，用户空间的 OpenSSL 处理 TLS，TCP 层看到的是加密后的字节流。一次写入回调、一个 TLS 记录和一个网络包之间没有固定对应关系。

| 观察点 | 内核源码入口 |
| --- | --- |
| IPv4 连接 | `net/socket.c` 的 `__sys_connect` → `net/ipv4/af_inet.c` 的 `inet_stream_connect` → `net/ipv4/tcp_ipv4.c` 的 `tcp_v4_connect` |
| 发送 | `net/socket.c` 的 `sock_sendmsg` → `inet_sendmsg` → `net/ipv4/tcp.c` 的 `tcp_sendmsg`、`tcp_sendmsg_locked`。后续包发送可观察 `net/ipv4/tcp_output.c` 的 `tcp_transmit_skb` |
| VirtIO 网卡 | `drivers/net/virtio_net.c` 的 `start_xmit`、`xmit_skb` 提交发送缓冲。接收侧可观察 NAPI 的 `virtnet_poll` |
| 等待与读取 | `fs/select.c` 的 `do_poll` 检查就绪。`sock_recvmsg` → `inet_recvmsg` → `tcp_recvmsg`、`tcp_recvmsg_locked` 把接收数据交回用户空间 |

在使用同版 `vmlinux` 的联网调试来宾中，先在 `tcp_v4_connect` 设断点，只运行无密钥探测，观察返回值和连接建立。随后用 `virtnet_poll`、`tcp_recvmsg` 区分网卡是否收到包、应用是否取走数据。TLS 错误另查来宾时钟、证书包和目标主机名。调试暂停会消耗超时预算，避免对真实密钥、请求头或正文做内存转储。

## 可复现实验

宿主已有 `.cache/json/include` 头文件后，从根目录单独编译[离线测试](../../tools/test-inference.cpp)。该测试直接包含实现以验证内部解析器，不需要再次链接源文件。

```sh
mkdir -p out/host
c++ -std=c++17 -fno-exceptions -fno-rtti -I.cache/json/include -Isrc \
    tools/test-inference.cpp -lcurl -o out/host/test-inference
out/host/test-inference
```

离线测试遍历同一 SSE 响应的所有单次切分点，逐字节输入交错工具调用，检查取消、错误类型、无效 UTF-8、截断和 JSON 输出。在 macOS 上使用系统 libcurl 8.7.1 通过。来宾网络、HTTPS 夹具、真实服务的认证和调用应分别记录，见[项目进度](../progress.md)。另有 `wireBudgets()` 用分片心跳越过旧 2 MiB 阈值，验证正常终止、8 MiB 上限和探测与错误正文的独立上限。对应故障与实测见[真实 DeepSeek 绘制](21-deepseek-live.md)。
