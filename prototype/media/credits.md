# Living Canvas 离线原型媒体清单

## 雪山相册

三张摄影作品均按 [Unsplash License](https://unsplash.com/license) 使用。山名沿用摄影师在作品页的标注。下载时保留原始构图，使用 Unsplash 提供的 2400 像素宽 JPEG，质量参数为 92。原型从本目录加载照片。

| 本地文件 | 山名 | 摄影师与原作品页 | 下载版本 |
| --- | --- | --- | --- |
| [everest-manzato.jpg](everest-manzato.jpg) | 珠穆朗玛峰 | [Mauricio Manzato](https://unsplash.com/photos/snow-capped-mountain-peak-against-a-clear-blue-sky-dCMSxWkzkbk) | [2400 × 1600](https://images.unsplash.com/photo-1741257067896-18b4b688766f?w=2400&fit=max&fm=jpg&q=92) |
| [matterhorn-kling.jpg](matterhorn-kling.jpg) | 马特洪峰 | [Jake Kling](https://unsplash.com/photos/matterhorn-peak-in-zermatt-Xjc0dlFdMKo) | [2400 × 1600](https://images.unsplash.com/photo-1787585497571-7bba10bdcc49?w=2400&fit=max&fm=jpg&q=92) |
| [yulong-chu.jpg](yulong-chu.jpg) | 玉龙雪山 | [CHU william](https://unsplash.com/photos/snow-capped-mountain-peaks-bathed-in-golden-sunlight-1jIrWuXfjoo) | [2400 × 1489](https://images.unsplash.com/photo-1772248874127-09d75367ba8a?w=2400&fit=max&fm=jpg&q=92) |

## 海岸航拍

[motion.mp4](motion.mp4) 改编自 Michal Marek 在 Pexels 发布的 [Waves Rushing And Splashing To The Shore](https://www.pexels.com/video/waves-rushing-and-splashing-to-the-shore-1409899/)，按 [Pexels 许可](https://www.pexels.com/license/) 使用。离线版本为 8 秒的 1280 × 720 无声循环短片。原片下载版本、剪辑与编码过程见 [motion.md](motion.md)。

## 本地文件校验

在本目录执行 `shasum -a 256 *.jpg motion.mp4`，与以下 SHA-256 校验值对照。

```text
e50e9c326ab39d8cb94c994e580c8752fb9a9cb1b67d12a4422937cbb5510e28  everest-manzato.jpg
f79d6ee6cc7690cdcebcedc5fcf3633efacfbaf9b94f3c2b312ebb516a48bb3f  matterhorn-kling.jpg
c95675daaec895f8b8131dedaa5fbba18b7473095398d5dd99b86d5444f2e7a9  yulong-chu.jpg
3b3cfe7227fdf05dc012c476d9b6d41fab9df8da4130e4a898e4c38da81d9335  motion.mp4
```
