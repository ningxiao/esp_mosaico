# ESP-Mosaico · 圣诞剧场

第一款 IDEA 面向 ESP32-S31 主机。五幕圣诞故事从雪夜敲门开始，到广场焰火结束。第六幕「江南灯会」可以单独进入。壁炉上的画框和石桥前的宫灯共用屏内 16×16 点阵，支持 28 款图案。赏灯、换图、四首八音盒和心愿灯旅程都能离线使用。

## 在这台电脑体验

根目录执行 `make sim`，打开 [本地剧场](http://127.0.0.1:8731/)。若已有服务，直接打开即可。停止服务用 Ctrl+C。端口冲突可用 `make sim PORT=8732`。

**开场曲**用雪橇铃和八音盒演奏《铃儿响叮当》，从「雪夜来访」接到「点亮木屋」，约 10 秒后随进屋收尾。浏览器首次需要互动才能发声时，轻点画面可从当前进度加入，点「重播」可听完整开场。主机短按实体 AI 键重播。

开场曲只播一次。静音、选曲、录音、语音播报和提前切幕会结束本轮配乐。若已在播放八音盒曲目，重播会保留该曲目。想重新听开场曲，先在八音盒暂停当前曲目，再点「重播」。

### 送一盏心愿灯

1. 开场约 10 秒后进入木屋，也可以在浏览器按 **3**。轻点空白处唤出控件，点「送一盏心愿灯」，选一幅点阵图案。
2. 选好便和雪人一起出门，约 11 秒后到达广场。**烟花只放一轮，约 5 秒。** 在烟花落幕前点「去江南放灯」，否则会自动回到木屋。
3. 石桥前的宫灯挂着刚选的图案。点「点亮心愿灯」收下祝福，点返回箭头回屋后可再玩一次。

全程可离线完成，旅程不会主动调用智谱。中途横滑切幕或回屋即可退出。自由观看、点选章节或语音进入烟花时也只放一轮，提前离开后不会被拉回木屋。

### 自由观看和交互

- 在主画面**左滑到下一幕，右滑到上一幕**，第一幕和第六幕首尾相接。浏览器也可以按住鼠标拖动。拖动时可预览相邻一幕，中途能反向或滑回。松手时横移达到屏宽的八分之一且至少是纵移的 1.5 倍才切一幕，否则回弹。按剩余距离减速滑行约 150–250 毫秒。浏览器开启「减少动态效果」后直接切换。滑动不改变音乐、亮度和图案，操作面板或滑杆时不会切幕。
- 从「设置 → 江南灯会」直达第六幕，浏览器也可按 **6**。两只驯鹿拉着圣诞老人的雪橇从左向右飞过月亮，身后星光闪烁渐隐，每 8 秒一轮。灯会动画按每秒 30 帧设计，前五幕为每秒 18 帧，实机帧率见[验证记录](docs/verification.md)。运行 `make demo` 可在 `artifacts/lvgl/flight.mp4` 连看两轮，`swipe.mp4` 演示跟手和回弹。
- 木屋底部有五个圆形按钮。从左到右，点音符选八音盒曲目，点点阵换壁画，轻点金色麦克风打开圣诞信箱，点灯泡打开灯光面板，点雪花出门。户外可点「回木屋」。浏览器数字键 1–6 可跳到指定一幕。
- 在江南灯会，点灯泡直接开关宫灯和河灯，点点阵或宫灯换图案，点最右侧的返回箭头回屋。空白处切换工具栏显隐。带心愿抵达时，先用金色按钮点灯，期间换图不会中断心愿。
- 六幕左上角都显示距北京时间 12 月 25 日零点的天数和时分秒。倒计时框宽度固定，天数和时分秒分区显示，数字等宽。倒计时与 Wi-Fi、时钟、设置在正常播放时闲置约 6.5 秒或打开面板后一起隐藏。设备未校时提示「等待校时」。圣诞当天显示「圣诞快乐」，26 日起自动倒数下一年。
- 出门可以听到木门、踏雪、滚雪球和拍雪声，雪人戴帽和圣诞老人送别时会响铃。回屋有一声轻柔的关门声和两声铃音。音乐暂停时保留动作音效，音量调到零可静音。运行 `make demo` 后，打开 `artifacts/lvgl/walk.mp4` 可单独试听。
- 浏览器的圣诞信箱初始为本地演示。可以试试“画一颗爱心”“播放平安夜”“把亮度调到 35”“我想看烟花”。离线回复来自预设规则。
- 在浏览器点「讲个雪夜故事」听当前一幕的故事。主机联网并配置智谱后，轻点金色麦克风，再点「听一段这里的故事」，上下滑动读信。点「停止播报」保留文字，点「收好来信」返回。主机正文 20 px，计时与辅助信息 17 px，主要按钮触控区至少 48×48 px。
- **回答语音播报默认开启**。离线用本机普通话演示，缺少本机音色时可读文字。右上角设置里开启「使用智谱标准 API」后，AI 用智谱「小陈」讲故事，也可开启深度推理。真实对话与合成按账号用量计费。点击回信或按 Esc 停播，设置中可单独关闭。
- 启用智谱后，长按金色麦克风说话，松开发送。浏览器可按 Esc 取消。模拟侧键短按重播，长按录音，松开发送。录音上限 15 秒。刷新页面会恢复本地演示。
- 点击“北极圈天气”可查询芬兰罗瓦涅米，遇雪自动换成雪花壁画。自定义地点由本机配置指定。查询时只将坐标传给 Open-Meteo。浏览器使用电脑网络和时钟。

## 从新工作区开始

主机开发需要 Git、Make、C 编译器、Python 3.10+、Node.js 22.20+ 和带 libx264 的 FFmpeg/ffprobe。完整工具链另需 Python 3.12、CMake 和 Ninja。详见[环境及构建](docs/esp.md)。

```sh
make tools
make test
make spec-check
```

将自己的参考包保存为 `irisfws/6bea7bca88d3.irisfw`。第一次 `make sim` 或 `make bundle` 会用 FFmpeg 生成素材。源码仓库不分发参考包。没有参考包也可以跑程序单测、规格检查与官方示例。

```sh
make setup
make doctor
make gsp-check
make check
make bundle
make session-preview
make quality-check
make lvgl-check
make perf-check
make demo
```

| 任务 | 入口 |
| --- | --- |
| 用 Codex 开发 | [AGENTS.md](AGENTS.md) · OpenSpec [基础剧场](openspec/changes/build-christmas-ai/tasks.md) / [灯会与倒计时](openspec/changes/add-jiangnan-festival/tasks.md) |
| 快速迭代动画与交互 | [浏览器模拟器](projects/christmas_ai/sim) · [共享 C 逻辑](projects/christmas_ai/core) · OpenSpec [飞越月亮](openspec/changes/animate-jiangnan-sleigh/tasks.md) / [六幕滑动](openspec/changes/swipe-theatre-scenes/tasks.md) |
| 开发真机界面 | [显示性能对照](docs/frame-pacing.md) · [走查与真机验收](docs/readiness.md) · [ESP-IDF 应用](projects/christmas_ai/main) · [LVGL 验证程序](tools/lvgl) |
| 复用联网与 AI 能力 | [ms_direct 组件](sdk/ms_direct) · [接入与隐私](docs/direct.md) |
| 复用小屏控件 | [ms_ui 接入示例](sdk/ms_ui/README.md) · [图标、配色和尺寸](sdk/ms_ui/theme.js) · OpenSpec [统一界面与开场配乐](openspec/changes/unify-theatre-ui/tasks.md) |
| 生成节日资产 | [LibTV、Blender MCP 与 FFmpeg](docs/art.md) |
| 本轮结果与限制 | [验证记录](docs/verification.md) · OpenSpec [小屏交互、心愿灯与显示性能](openspec/changes/improve-theatre-experience/tasks.md) / [界面、音效和密钥](openspec/changes/polish-theatre-controls/tasks.md) / [跟手与雪橇](openspec/changes/smooth-theatre-motion/tasks.md) / [真机准备](openspec/changes/review-theatre-readiness/tasks.md) / [回答播报](openspec/changes/voice-christmas-replies/tasks.md) / [真实联调](openspec/changes/verify-live-narration/tasks.md) |

## 私人配置

`make tools` 在不存在本地配置时从 [.env.example](.env.example) 创建 `.env`。不要把值粘贴到聊天或命令行。用 `make env-check` 验证格式。修改后重启模拟器。

| 本地字段 | 用途 |
| --- | --- |
| `WIFI_SSID`、`WIFI_PASSWORD` | 开发网络参数。只检查格式与打包泄漏，不切换电脑网络，不自动下发到主机 |
| `GLM_API_KEY`、`AI_LIVE` | 智谱标准 API 密钥。值为 1 且有密钥时，界面才显示真实服务开关 |
| `GLM_CHAT_MODEL`、`GLM_REASONING_MODEL` | 模拟器默认对话与深度推理模型，分别为 glm-4-flash-250414 和 glm-5.3-flash |
| `GLM_ASR_MODEL`、`GLM_TTS_MODEL`、`GLM_TTS_VOICE` | 模拟器语音识别、合成及音色，默认 glm-asr-2512、glm-tts、xiaochen |
| `WEATHER_LAT`、`WEATHER_LON` | 可选十进制度数，两个都填写才使用自选地点 |

`make check` 不访问模型。`make smoke-glm` 会请求真实合成、识别和场景控制，可能计费。模拟器仅监听 127.0.0.1，浏览器收不到密钥。开启真实能力后，同一电脑的本地程序仍可能调用此服务，调试结束应关闭服务。

安装后主机有供电即可独立运行。离线可看六幕、切换场景和听音乐。使用 AI 时，在 Vibe Mode 配置 Wi-Fi，主机通过 HTTPS 直接访问智谱。圣诞信箱里可以单独开关「回答播报」。

- **标准版**在剧场设置中手动输入自己的 API Key，重启后清除。没有电脑导入入口。
- [**个人自用版**](docs/daily.md)用 `make daily-bundle` 单独构建，去掉性能采样和网络调试。导入或手输密钥后仅在本次会话可用。想在重启后继续用 AI，点「设置 → 设置口令并保存」，在主机上两次输入相同的四位数字 PIN 并保存。以后每次重启点「解锁智谱」，输入 PIN 即可，无需连接电脑。四位 PIN 仅防日常误用，只适合可信自用机。请勿将密钥或 PIN 发到聊天中。
- **调试版**可在设置中开启「性能」。重启后清除会话密钥，可再次导入，无需重装。

个人自用版和调试版支持 USB 加密导入。用数据线连接可信的 Mac 后，在访达中双击项目根目录的 [导入智谱.command](导入智谱.command)，或运行 `make session-key`。工具核对主机和安装记录后，从电脑的 `.env` 读取 `GLM_API_KEY` 并加密发送给设备。导入成功即可拔线。详见[导入与使用边界](docs/direct.md)。

## 素材与发布

动画来自用户提供的 [Rainbow.Cai《圣诞剧场 · 点阵氛围灯》](https://mosaico.ai/zh-hans/software/3L8wYwgvsP87) 参考包。本项目重新实现了交互与程序，使用原片帧序列做本地验证。原作程序不参与构建。本地包、截图、演示视频均包含参考画面，现阶段不可上传市场。

`make bundle` 生成标准版开发包，`make session-preview` 在独立目录生成个人调试预览包，保留已安装版本的 ELF 和回执。执行 `make release-check` 应拦截当前版本。未来更换为有发行权的动画时，需要连同素材清单、打包规则和测试一起更新，再用官方工作流校验市场 ZIP。构建命令不会上传或写设备。
