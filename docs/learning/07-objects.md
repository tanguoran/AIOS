# 07 一次 put 如何跨过重启

从 [挂载脚本](../../board/virt/overlay/etc/aios-data)、[Core 入口](../../src/main.cpp)、[能力分派](../../src/core.cpp) 读到 [对象存储](../../src/store.cpp)。本节对应 Linux 6.18.7、ARM64 virt 和 ext4，讨论单机、单写入进程下的小型文本对象。

## 先区分三种生命周期

| 状态 | 所在位置 | 失效条件 |
| --- | --- | --- |
| 当前行、提示符、连接与订阅 | Shell 和 Core 的进程内存 | 清屏只影响显示，断开连接会失去对应订阅 |
| 启动配置与可执行文件 | initramfs 展开的根文件系统 | 系统重启后重新从归档展开 |
| 对象内容与修订号 | 独立的 ext4 文件系统 `/data/objects` | 只要保留并再次挂载同一块虚拟数据盘即可恢复 |

命令行启动时，[run.sh](../../tools/run.sh) 用 virtio-blk-pci 将 `out/state/objects.img` 接入 QEMU。初次创建使用[空盘模板](../../tools/data_disk.py)。来宾里 BusyBox init 在启动 Core 前执行 `/etc/aios-data start`，把 `/dev/vda` 挂载到 `/data`。Core 比较根目录和数据目录的 `st_dev`，并检查后者确实是目录。若挂载失败，传给 Store 的目录为空，所有对象操作都返回 `storage`，避免把临时文件误认成持久化数据。

## 数据如何找到自己的文件

1. Shell 输入 `put note hello`，通过 IPC 调用 `object.put`。Core 从连接的对端凭据得到 UID，先检查能力权限。调用参数中没有可供客户端指定的 UID。
2. Store 用 `(uid, key)` 标识对象。每个 UID 最多持有 64 个对象。键只允许 1 至 32 个 ASCII 字母、数字、下划线或短横线，列表按键的 ASCII 字节顺序排列。值占 1 至 256 字节，保留传入的空格。[UTF-8 校验](../../src/text.hpp) 拒绝非法编码、C0、C1、DEL、Unicode 行与段分隔符以及双向格式控制字符。中文以编码字节数计入上限。
3. 文件名由十进制 UID、短横线和键的小写十六进制编码组成，例如 UID 1000 的 `note` 对应 `1000-6e6f7465`。这样在 macOS 常见的大小写不敏感卷上，`A` 和 `a` 也能分别保存。目录属主是 Core 的有效 UID，权限 0700。文件同属 Core，权限 0600。文件名里的 UID 用于逻辑隔离，访问控制依赖 Core 的权限检查和文件系统权限。
4. 路径按分量逐层 `openat` 并使用 `O_DIRECTORY | O_NOFOLLOW`，拒绝 `..` 和符号链接。启动时在目录描述符上取得非阻塞排他 `flock`，避免另一个遵守相同约定的 Core 干扰写入。读取只接受属主和权限匹配、硬链接数为 1 的普通文件。打开前后检查设备号和 inode，避免读到被替换的目标。

文件记录的布局如下。

| 偏移 | 长度 | 含义 |
| --- | --- | --- |
| 0 | 4 字节 | 格式标识 `AIO1` |
| 4 | 8 字节 | 大端无符号修订号，首次写入为 1，后续逐次增加 |
| 12 | 1 至 256 字节 | UTF-8 文本，长度由文件总大小减 16 得到 |
| 末尾 | 4 字节 | 大端 CRC-32，覆盖规范文件名与前述三个字段 |

读取时按当前文件名和内容重新编码，比对完整记录。错误的格式标识、零修订号、截断、错放或校验失败返回 `corrupt`，更新时也拒绝覆盖损坏记录。CRC 用于发现意外损坏，不提供身份认证、加密或防回滚。当前版本只保留最新值，没有历史版本链。

## 写入、可见与持久化

```text
load old revision
    → openat(.pending, O_EXCL) → write → fsync(file) → close
    → renameat(.pending, object) → fsync(directory)
    → publish object.changed → reply
```

Core 在单一事件循环中串行处理请求。创建数据目录时同步父目录。每次写入在同一目录创建临时文件，处理短写和信号中断，先同步内容，再用一次改名替换目标，最后同步包含目录项的目录。文件描述符和目录描述符对应不同的同步对象。

- **改名前进程退出**。旧文件仍可见。下次持锁启动时，检查并删除未提交的普通临时文件。
- **改名成功、目录同步失败**。新值可能已经可见，崩溃后的持久性仍不确定。Core 返回 `storage`，不发布成功事件。客户端应先读取对象和修订号，再决定是否重试。
- **目录同步成功、回复丢失**。数据可能已提交。重复 `put` 会产生新的修订号，即使内容相同。订阅仅用于通知，重连后应主动查询。

持久性还取决于虚拟块设备及宿主存储是否兑现刷新请求。进程退出测试和正常重启不能替代断电实验。写入期间的同步 I/O 会阻塞当前 Core 事件循环，后续若引入异步写入，需要保留每个键的提交顺序与事件顺序。

## Linux 6.18.7 观察点

| 动作 | 源码位置与入口 |
| --- | --- |
| 解析相对目录的路径 | `fs/open.c` 的 `do_sys_openat2`，`fs/namei.c` 的 `do_filp_open` |
| 取目录锁 | `fs/locks.c` 的 `SYSCALL_DEFINE2(flock, ...)` 和 `flock_lock_inode` |
| 写入页面缓存 | `fs/read_write.c` 的 `vfs_write`，`fs/ext4/file.c` 的 `ext4_file_write_iter` |
| 同步文件和目录 | `fs/sync.c` 的 `do_fsync`、`vfs_fsync_range`，`fs/ext4/fsync.c` 的 `ext4_sync_file` |
| 原子替换目录项 | `fs/namei.c` 的 `do_renameat2`、`vfs_rename`，`fs/ext4/namei.c` 的 `ext4_rename` |
| 块请求进入 virtqueue | `drivers/block/virtio_blk.c` 的 `virtio_queue_rq` |

沿系统调用观察写入时，`write` 返回只表示内核接收了数据。页面回写、文件系统日志提交和块设备请求可能在其他线程发生，单次用户写入与块请求数量没有一一对应关系。

## 复现实验

在项目根目录单独运行 [对象测试](../../src/test_store.cpp)。它使用独立临时目录，检查 UID 隔离、容量、排序、UTF-8 边界、权限、锁、损坏记录和重新打开后的修订号。子进程在已提交两次后另写一份残缺临时文件并直接退出，父进程验证重启后仍看到第二次提交。

```sh
make -C src OUT="$PWD/out/host" "$PWD/out/host/test-store"
out/host/test-store
```

运行 `make run` 后执行以下实验。先确认 `status` 返回 `storage=ready`，并用 `list` 确认实验键未被使用。若已有同名对象，换一个空闲键，避免覆盖已有值。

```text
watch
put lab07 hello
get lab07
clear
get lab07
reboot
```

重启后执行 `get lab07` 核对值和修订号，再执行 `put lab07 second` 和 `get lab07`，检查修订号递增。若要继续接收事件，需再次输入 `watch`。最后执行 `poweroff`。

调试时按照 [README 的内核调试步骤](../../README.md) 接入 LLDB。系统进入 Shell 后暂停来宾，分别在 `ext4_sync_file`、`vfs_rename` 设置断点，恢复执行并提交一次新值。对比两次同步之间的改名调用。遇到客户端超时，先重新查询修订号，避免重复提交。
