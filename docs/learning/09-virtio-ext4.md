# 09 从一次 put 跟到 VirtIO 块设备

先读 [07 对象提交](07-objects.md)。这里从驱动角度回答一个问题。Shell 明明只写入十几个字节，为什么 LLDB 会在内核线程 `kjournald2` 里停下？

下文的串口记录和调用栈来自 Phase 2 的 `object.put` 实验。v0.0.4 的[工作日闹钟](12-clock-core.md)复用相同的文件同步与替换流程，记录单独存放在 `/data/objects/alarms/`。确认写入后，Runtime 收到新的修订号，通用订阅者不会收到 `object.changed`。[协议工作台](13-protocol-workbench.md)的 `ask` 只传递本地问答，不将提问写入对象盘。

## 一块盘如何出现

[构建脚本](../../tools/build-linux.sh) 在 Debian 构建机中用 mke2fs 创建 32 MiB 的空白 ext4 文件系统，块大小为 4 KiB，卷标为 AIOSDATA。它在临时普通文件上操作，经 e2fsck 只读检查后压缩为 `out/images/data-empty.img.gz`。只有 [首次创建虚拟盘](../../tools/data_disk.py) 才解压模板。多个副本有相同的文件系统 UUID，本实验每台来宾只接一块数据盘。

| 启动入口 | 持久状态 |
| --- | --- |
| UTM 中的 AIOS Canvas Protocol（v0.0.4） | `out/AIOS-Protocol.utm/Data/objects.img` |
| 旧版 AIOS Living Canvas（v0.0.3） | `out/AIOS-Canvas.utm/Data/objects.img` |
| 旧版 AIOS Phase 2（v0.0.2） | `out/AIOS-Phase2.utm/Data/objects.img` |
| `make run`、`make debug` | 共用 `out/state/objects.img`，一次只运行一个 |
| `make test` | 每轮新建临时盘，跨两次 QEMU 进程复用，再另测缺盘启动 |
| `make test-protocol` | 单独的临时盘，在来宾重启前后核对闹钟修订号 |

[QEMU 启动脚本](../../tools/run.sh) 将 raw 文件接到 virtio-blk-pci。ARM64 virt 的设备树描述 PCI 主桥，Linux 枚举 PCI 设备，VirtIO 传输层与块驱动分两步匹配。对照 Linux 6.18.7 的源码，从 `drivers/virtio/virtio_pci_common.c:682` 的 `virtio_pci_probe` 读到 `drivers/virtio/virtio.c:270` 的 `virtio_dev_probe`，再定位 `drivers/block/virtio_blk.c:1430` 的 `virtblk_probe`。前者负责接入 PCI，总线层匹配设备并协商特性，块驱动建立队列并注册磁盘。

本次 HVF 串口中有两行关键记录，省略时间戳。

```text
virtio_blk virtio0: 2/0/0 default/read/poll queues
virtio_blk virtio0: [vda] 65536 512-byte logical blocks (33.6 MB/32.0 MiB)
```

65536 × 512 是 32 MiB 的虚拟容量。512 字节是设备逻辑块大小，ext4 的 4 KiB 是文件系统分配单位。整盘已含文件系统，所以挂载点用 `/dev/vda`，没有分区号。根文件系统依然来自 initramfs。

[启动脚本](../../board/virt/overlay/etc/aios-data) 最多检查三轮设备节点，以 nodev、nosuid、noexec 挂载到 `/data`。观察 `fs/namespace.c:4206` 的 mount 系统调用和 `do_mount`。挂载失败时不会格式化或写入根文件系统。关机时 BusyBox init 运行 shutdown 动作，调用 sync，再把数据盘重新挂成只读。串口中可查找 `EXT4-fs (vda)` 的 `r/w` 和 `re-mounted ... ro`。

## 对照相机驱动理解队列

可以把 virtqueue 和相机的数据队列对照着读，关注提交、所有权和完成通知。

1. **提交的数据**。Core 对临时文件执行 write 和 fsync。沿 `fs/sync.c` 的 `do_fsync → vfs_fsync_range` 到 `fs/ext4/fsync.c:129` 的 `ext4_sync_file`。本盘使用 ordered 模式。内核等待指定范围回写和相关日志事务提交，必要时发设备刷新请求。文件完成后还有 renameat 和目录 fsync。
2. **合并与分发**。文件数据与元数据都可能产生块 I/O。可从 `block/blk-core.c` 的 `submit_bio`、`block/blk-mq.c` 的 `blk_mq_submit_bio` 观察请求的合并与分发。驱动的 `virtio_queue_rq` 处理单个请求，`virtio_queue_rqs` 可批量提交。只在前者设断点可能漏掉实际 I/O。
3. **交给设备**。`drivers/block/virtio_blk.c:139` 的 `virtblk_add_req` 组织头、数据和状态的 scatterlist。写盘时设备读取请求头和数据，写回状态。读盘时设备还要写回数据。跟到 `drivers/virtio/virtio_ring.c` 的 `virtqueue_add_sgs`。是否立即通知后端取决于批处理和通知抑制。设备仍持有描述符时，驱动不能提前复用对应缓冲区。
4. **回收**。本次使用普通队列。`virtblk_done` 在完成回调中用 `virtqueue_get_buf` 逐个取回令牌，找到原来的 request，调用 `blk_mq_complete_request`。单次块请求完成、日志提交完成、对象最终确认是三个不同的观察点。对 `object.put`，Core 只有在目录同步成功后才发布 `object.changed`。

## 在本机捕获调用栈

使用单独的 TCG 调试来宾，不必停止 UTM。已有镜像时在项目根打开两个终端。第一个终端创建临时盘，启动后会暂停在第一条指令前。下列实验保留临时盘便于复查。

```sh
lab=$(mktemp -d build/trace.XXXXXXXX) && tools/run.sh debug "$lab/trace.img"
```

第二个终端执行[断点脚本](../../tools/trace-put.lldb)。它连接 127.0.0.1 的 1234 端口，设置一次性硬件断点并继续运行。需要匹配当前 Image 的 vmlinux。

```sh
lldb --no-lldbinit --batch -s tools/trace-put.lldb
```

**在第一个终端看到提示符后，第一条命令直接输入 `put trace from-lldb`。** Shell 延迟建立连接。若先运行 status，首次 connect 就会提前触发。不要在此实验中并发执行其他写入。脚本依次捕获连接、第一次同步、一个块请求、改名和第二次同步，自动脱离。输入 `get trace` 核对内容，最后输入 `poweroff`。

本次实测从 `build/logs/phase2-debug-lldb.log` 提取的调用顺序如下。为便于阅读，调用栈从调用者向被调用者排列，省略部分中间帧。

```text
1  __sys_connect → __sys_connect_file → unix_stream_connect
2  do_fsync → vfs_fsync_range → ext4_sync_file
3  kjournald2 → jbd2_journal_commit_transaction → jbd2_write_superblock
   → submit_bh → submit_bio → blk_finish_plug → blk_mq_flush_plug_list
   → virtio_queue_rqs → virtblk_add_req_batch → virtblk_add_req
4  __do_sys_renameat → do_renameat2 → vfs_rename
5  do_fsync → vfs_fsync_range → ext4_sync_file
```

第 3 个断点捕获的是日志超级块更新。内核线程可以代表多个写入者提交事务，因此这份栈不能证明该请求直接携带了字符串内容，也不能把一次 put 换算成一次块写。可进一步阅读 `fs/jbd2/journal.c` 和 `fs/jbd2/commit.c`。两个同步断点命中同一函数，对照 [persist](../../src/store.cpp) 中的顺序，第一次同步临时文件，第二次同步包含它的目录。两次在函数入口读到的 x0 地址不同。启用编译优化后，调试信息中的参数可能失真，脚本只展示函数名、源码位置及入口寄存器。

串口日志在 `build/logs/phase2-debug-serial.log`。若调试暂停导致客户端超时，先核查对象修订号，避免重发写入。若没有数据盘，先在 `out/images/linux.config` 中检查 PCI_HOST_GENERIC、VIRTIO_PCI、VIRTIO_BLK、EXT4_FS 已内建，再查 vda 枚举和挂载日志。修复时先在关机状态备份原盘，避免用空盘模板覆盖历史数据。
