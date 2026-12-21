# 海岸航拍短片

[motion.mp4](motion.mp4) 用于 AIOS 离线交互原型。它展示海浪涌过礁石的俯视镜头，时长 8 秒，分辨率 1280 × 720，每秒 25 帧。视频采用 H.264 High、YUV 4:2:0、BT.709，封装为 MP4，无音轨。文件大小为 4,518,335 字节。

## 来源与许可

原作由 Michal Marek 拍摄，发布于 Pexels。原片页面为 [Waves Rushing And Splashing To The Shore，编号 1409899](https://www.pexels.com/video/waves-rushing-and-splashing-to-the-shore-1409899/)。本原型按 [Pexels 许可](https://www.pexels.com/license/) 使用和改编该素材。请保留来源说明，后续分发时遵循原许可。

## 制作记录

采用原作的 [1920 × 1080、25 fps 版本](https://videos.pexels.com/video-files/1409899/1409899-hd_1920_1080_25fps.mp4)。从第 7 秒至第 16 秒截取海浪运动，用 FFmpeg 7.1 裁切构图，调整对比度和海水色调。以原片第 11 秒作为循环起点，在成片第 4 至 5 秒交叉淡化两段浪花。视频结尾与开头来自原片的相邻帧，便于连续播放。使用 libx264 两遍编码，将 MP4 索引移至文件前部。

| 文件 | SHA-256 |
| --- | --- |
| 原片 HD 版 | `bbdf30b9008ee8e67739cc8b7a0aa84769e03a67223cbd022ee326ccf2a792d2` |
| motion.mp4 | `3b3cfe7227fdf05dc012c476d9b6d41fab9df8da4130e4a898e4c38da81d9335` |
