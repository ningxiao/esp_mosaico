# 冬夜八音盒美术资产

OpenSpec `build-christmas-ai` 的任务 2.2 和 2.3 使用下述资源。原作参考包、账号凭据和开发者配置均无需提供给素材工具。

## 雪花挂饰

![球体红釉，金色雪花浮雕](../projects/christmas_ai/art/bauble.png)

`projects/christmas_ai/art/bauble.png` 是本项目原创的 512 × 512 RGBA 图。金色挂孔中心约在 (50%, 8%)，球心约在 (50%, 58%)。界面可在 48 至 128 像素宽度使用。模型以 28 道黄铜棱呼应屏内点阵主题数，雪花的金线沿球面弯曲，红色釉料使用细颗粒噪声。

在安装了 Blender 5.3.1、blender-mcp 1.0.3 的开发机上，进入仓库根目录运行。Python 解释器需要安装 mcp，两个命令应在 PATH 上。以下为 uv 工具安装方式对应的示例。

```sh
~/.local/share/uv/tools/blender-mcp/bin/python tools/art/render.py
ffprobe -v error -show_entries stream=width,height,pix_fmt projects/christmas_ai/art/bauble.png
```

入口通过 MCP 标准输入输出调用 `execute_blender_code_for_cli`，在临时空白场景中运行 `tools/art/bauble.py` 并写入 PNG。使用 Cycles 和透明背景，无需打开已有工程或运行常驻服务。

## LibTV 分镜

个人画布“冬夜八音盒 · 圣诞剧场分镜”用 LibTV CLI 1.2.1 编写。画布只含原创文字及节奏指导，不上传固件或私有素材，不运行付费模型。以下为分镜设计意向，具体画面以模拟器为准。

| 分镜 | 时长 | 视觉重心 |
| --- | --- | --- |
| 01 · 雪中来访 | 5.28 s | 雪地冷光转门廊暖光 |
| 02 · 一簇炉火 | 5.06 s | 壁炉、树顶、屋梁渐次点亮 |
| 03 · 雪花八音盒 | 4 s 循环 | 火光呼吸和珐琅挂饰 |
| 04 · 雪地来信 | 11.06 s | 雪人、灯街与红围巾 |
| 05 · 冬夜焰火 | 5 s | 焰火渐密，结束后自动回屋 |

另有“美术 · 冬夜挂饰”节点从第三幕分出，共六个节点和五条连线。已登录的画布所有者可用 `libtv project list --team-id 0 --name '冬夜八音盒 · 圣诞剧场分镜'` 查找，使用 `libtv project <画布 UUID>` 检查节点和连线。画布无需绑定到本地项目。运行模拟器无需登录 LibTV。

## 江南灯会

[江南雪夜原图](../projects/christmas_ai/art/jiangnan.png)和[雪橇版](../projects/christmas_ai/art/jiangnan-sleigh.png)由 ImageGen 生成。雪橇队以用户标注的画宽 60.3%、画高 23.4% 附近为中心，星光向左延伸。第一次加入[桥上游客](../projects/christmas_ai/art/jiangnan-festival.png)后，在小屏上发现人数和鱼灯亮度分散视线。各版独立保存，生成式局部修改可能造成少量纹理差异。

[桥面定稿](../projects/christmas_ai/art/jiangnan-family.png)保留左侧缓坡上的现代一家三口，羽绒服、背包和一盏小鱼灯在近看时可见。桥顶留空。为避免飞行时天空出现两支雪橇队，`make festival` 用 FFmpeg 将江南雪夜原图的天空与桥面定稿沿远山薄雾斜向羽化，得到 `artifacts/media/jiangnan-plate.png`。

底图经 Lanczos 缩至 320×320，保留全分辨率色度再轻度增强亮度细节，最后转换为 RGB565。固件只嵌入一张 204,800 B 底图。[共享绘制程序](../projects/christmas_ai/core/jiangnan.c)直接在已有帧缓冲依次画飞行队伍、莲花灯、雪和带图案的宫灯。浏览器用同一程序预制亮灯和熄灯两条 8 秒、240 帧的循环，点阵由页面独立更新。桥上鱼灯属于原画，灯光开关控制前景宫灯和河灯。

### 雪橇飞越月亮

[绘图脚本](../tools/art/sleigh.c)用 Cairo 在 5 倍尺寸绘制两帧 38×30 的圣诞老人和雪橇、十六帧 30×26 的驯鹿跑姿。缩小后按行去掉两端透明区域，保留 ARGB4444 色彩与透明度。像素和索引共 12,714 B。[生成的头文件](../projects/christmas_ai/core/flight_art.h)随源码提供。仅在修改造型时需要 Cairo 和 pkg-config，在 macOS 可用 `brew install cairo pkgconf`，然后依次运行 `make sleigh-art`、`make festival` 和 `make demo`。

[飞行层](../projects/christmas_ai/core/flight.h)按帧号计算上升轨迹、缰绳弧度和星光。两只驯鹿步伐错开四帧，与雪橇分别在第 99、119、143 帧附近经过月心（从 0 计）。320 像素底图上每次前进 1.5 像素，以八分之一像素坐标插值预乘颜色和透明度，使用一行 312 B 的临时空间。雪橇队每秒 30 步，环境雪花保持每秒 18 步，宫灯图案每秒 6 步。每帧只回看最近 45 帧的轨迹，星粒在 1.5 秒内闪烁、散开并淡出。切换宫灯时沿用播放位置，无需重新积累尾迹。用 `bash tools/lvgl/bench.sh --flight` 比较开关飞行层的本机绘制时间。

## FFmpeg 动画与验收录像

`make media` 还会重新生成五段圣诞动画。脚本核对用户参考包及各成员的 SHA-256、帧索引、帧数、尺寸和 JPEG 边界。只提取动画分区的画面，不运行原应用。浏览器保留 384×384，第二幕未点火的首帧供壁炉关闭时局部混合。设备使用 16 字节对齐的基线 JPEG 索引。

`make quality-check` 使用相同原始帧分别编码旧版和新版，逐帧复核读取量。新版保持 320×320 和 Q7，离线增强亮度细节并让编码器优化每帧的 Huffman 表。FFmpeg 在制作阶段完成这些操作，播放逻辑不变。命令输出五幕亮度结构相似度、两种负载的 CPU 时间和 `artifacts/lvgl/quality.png`。对照图左旧右新，按六幕顺序排列，用相同的显示放大比例，不含菜单和宫灯。灯会单张原画没有参与五幕平均值。

`make media-check` 验证视频逐帧时间戳及设备动画解码。运行 `make demo` 可在 `artifacts/lvgl/` 查看 480×480 的 LVGL 录像。木屋与灯会演示包含触控交互与 C 八音盒配乐，飞行与滑动演示静音。另存 `flight.png` 供检查雪橇经过月面的画面。

| 文件 | 内容 | 时长 |
| --- | --- | --- |
| `theatre.mp4` | 五幕和点阵菜单，木屋停留时间稍作延长 | 31 秒 |
| `jiangnan.mp4` | 木屋入场与灯会互动 | 24 秒 |
| `flight.mp4` | 从宫灯后飞出，完整播放两轮 | 16 秒 |
| `swipe.mp4` | 跟手预览、回弹和首尾切幕，触点仅为演示标记 | 8 秒 |
| `flight.gif` | 从驯鹿经过月面开始，无限循环 | 8 秒 |

含参考动画的转码文件、对照图和运行录像只供本地验收。已登录用户也可查看[LibTV 文字分镜](https://www.liblib.tv/canvas?projectId=eb7ba584d92f400b91a11cd16b2e5353)。
