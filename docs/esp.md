# ESP-Mosaico 开发环境

## 工具约定

在仓库根目录执行命令。本机验证环境为 macOS Apple Silicon、Node 24.14.1、Python 3.12.11 和 ESP-IDF 6.2.0。开发指引见 [Mosaico 官方文档](https://mosaico.ai/zh-hans/guide/develop)。本仓库使用独立工具目录，保留主工程历史。

| 组件 | 锁定版本或来源 |
| --- | --- |
| ESP-Mosaico Vibe | [9c647e2](https://github.com/esp-mosaico/esp-mosaico-vibe/tree/9c647e224a7afd3c61de50a2c947eb2331ea1395) |
| Mosaico Utils 和 BSP | Vibe 子模块分别固定到 `6dd9695` 和 `9221601` |
| ESP-IDF | [7b9cc1a](https://github.com/espressif/esp-idf/tree/7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe) |
| ESP 依赖 | [dependencies.lock](../projects/christmas_ai/dependencies.lock)，含 LVGL 9.5.0 |
| OpenSpec 和中文字体转换 | [package-lock.json](../package-lock.json)，分别为 2.4.1 和 1.5.3 |

用 `make tools` 安装本地 Node 依赖。用 `make setup` 完成这一步并额外安装 IDF、板级支持、专用 Python 环境及示例，首次运行需要联网。为 `.tools`、构建输出及下载缓存预留数 GB 空间。如遇已有不同版本，脚本会停下以保留原工作目录。更新前先检查该目录中的改动。

macOS 可用 Xcode 命令行工具提供编译器及 Make。其余基础依赖可按需安装。

```sh
brew install node python@3.12 cmake ninja ffmpeg pkgconf jpeg-turbo
make setup
make doctor
```

`source scripts/esp-env.sh` 可在 bash 或 zsh 中进入 SDK 环境，作用于当前 shell。该脚本不加载 .env。每次执行 make 设备命令也会独立激活 IDF。Mac 自带 bash 3.2 上，IDF 可能提示无法加载自动补全，不影响编译。

## 模拟与构建

1. `make gsp-check` 在官方 hello_mosaico 模板中运行无头模拟、注入按键并比较前后截图。每次报告在 `.tools/hello-run-*/report/`。它验证 GSP 工具链。
2. `make sim` 用浏览器验证本项目。FFmpeg 生成五幕 MP4 和灯会的亮灯、熄灯两段循环，Python 在本机加载 C 动态库，供输入、配乐和模型适配使用。只提供固定资源与同源接口。该服务不参与设备运行。
3. `make check` 运行 OpenSpec 严格检查、C 状态与音乐、共用图标、灯会与倒计时、SDK 主机测试、JavaScript 语法、Python 回归以及媒体检查。仅程序检查可用 `make test`。完整 SDK 模拟请求测试需要先有 IDF 构建缓存中的 cJSON。
4. `make build` 在 `projects/christmas_ai/build` 构建程序，首次解析组件可能需要网络。`make bundle` 增加场景资源、更新包与本地检查。修改 sdkconfig.defaults 后，已有 build/sdkconfig 的值会优先，注意复核实际配置。字体生成器从 LVGL 自带思源黑体生成 20 px 正文字库 `snow_han.c`（含 6,763 个汉字）和 17 px 状态字库 `snow_hud.c`。两套字库的数字均等宽，授权说明随固件保留。
5. `make lvgl-check` 要求先有构建生成的字库和资源，并能用 `pkg-config --exists libturbojpeg` 找到解码器。它编译实际设备界面代码，用内存显示器和模拟触摸执行测试，输出 480×480 截图至 `artifacts/lvgl/`。主机验证替代板级 I/O、硬件 JPEG 解码、音频及网络。帧率、麦克风、重连和内存仍需实机验证。
6. `make demo` 运行同一套 LVGL 验证，在 `artifacts/lvgl/` 生成带《铃儿响叮当》开场的 `theatre.mp4`、独立试听 `opening.wav`、含手动换图和灯光操作的 `jiangnan.mp4`，以及无控件截图 `jiangnan-full.png`。雪橇双循环录像、循环动图及月面截图分别保存在 `flight.mp4`、`flight.gif`、`flight.png`。另有 8 秒的 `swipe.mp4` 展示跟手与回弹，13 秒的 `walk.mp4` 单独演示出门、堆雪人和回屋的动作音效。
7. `make perf-check` 在 LVGL 模拟器按 1 毫秒步进复核六幕和横滑。只有调试版设备可在设置中开启「性能」。详见[走查和真机判据](readiness.md)。
8. 用 `make session-preview` 将新调试包隔离构建到 `.tools/session-preview/projects/christmas_ai/build/`，保留现有安装回执和匹配的 ELF。详见[调试版导入流程](direct.md)。
9. `make daily-bundle` 单独构建[个人自用版](daily.md)。它和标准手输版均在编译期删除性能面板、逐帧诊断和 Iris TCP。若旧的本地 build/sdkconfig 仍开启 CONFIG_ESP_IRIS_TRANSPORT_TCP，先备份，再仅将此选项改为 n 并重新配置。

### 复用小屏控件

网页和 LVGL 共用 [theme.js](../sdk/ms_ui/theme.js) 中的图标路径、颜色和 480 px 基准尺寸。网页直接使用 SVG。设备和桌面 LVGL 模拟器在 CMake 配置时调用 [generate.cjs](../sdk/ms_ui/generate.cjs)，将图标和渐变预先转换成 LVGL 资源。调整主题后可用 `node sdk/ms_ui/generate.cjs --check` 离线校验，再重新构建。两端字体、透明混合和视频编码可能造成局部像素差异。

其他 IDEA 将 `sdk/ms_ui` 加入 `EXTRA_COMPONENT_DIRS`，在应用组件的 `PRIV_REQUIRES` 中添加 `ms_ui`，引入 [ms_ui.h](../sdk/ms_ui/include/ms_ui.h)。用 `ms_ui_pill` 创建圆角底板，`ms_ui_key` 创建圆形按钮，`ms_ui_primary` 创建带图标的主按钮。应用自行绑定事件和状态，用 `ms_ui_recording` 切换录音外观。组件无需剧场媒体、联网或账号。

### 小屏回归检查

- 查看 `countdown-fixed.png` 中的「05:18:10」。主机倒计时框固定为 208×52 px。测试覆盖 00–59 秒的时分秒区域位置和宽度、364 天、等待校时、圣诞当天、R60 圆角和右侧状态栏。顶栏左侧倒计时与右侧 160 px 状态栏间留出 64 px 空隙，显示场景背景。
- 对照 `wish-sky.png`、`wish-dark.png`、`wish-lit.png` 检查烟花、江南待点灯及亮灯祝福，再看 `story.png` 的长信阅读区和停播按钮。
- 标准版和个人调试版使用相同界面源码。通过内存屏幕比较局部刷新结果和整帧像素，另测小缓冲回退。真实传输耗时与撕裂需在主机上复核，参见[显示设计与测量方法](readiness.md)。

## Codex

在 Codex 中以仓库根为工作区。项目的 OpenSpec 技能在 `.agents/skills/`，官方技能通过相对链接指向固定版 Vibe，完整初始化后可用。`.codex/config.toml` 声明乐鑫 ESP-Pilot 与组件注册表 MCP。新会话中检查项目受信任状态、技能发现和 MCP 连接。不需要 MCP 即可执行上述 make 命令。当前交付验证了命令行工具，没有验证这两个远端 MCP 的登录及连接。

## 首次实机验收

1. 取得写入授权后，先识别目标设备，核实 16 MiB Flash、Recovery 至少 0.3.0、供电与回退路径。更新包含分区表，应先确认现有应用及其数据是否需要备份。
2. 使用官方 [Vibe 设备工作流](https://github.com/esp-mosaico/esp-mosaico-vibe/tree/9c647e224a7afd3c61de50a2c947eb2331ea1395) 安装已检查的 .irisfw。不要使用 IDF 结尾的通用直刷提示。保留设备现有 Bootloader 与 Vibe Mode。
3. 不配网先验证五幕、江南灯会、返回、点阵、四首音乐、壁炉、倒计时等待校时和背光。左右各滑一轮，确认首尾循环、短划和滑杆不误切。试一次「送一盏心愿灯」。无论从哪一幕进入，烟花都只播一轮约 5 秒后回屋，提前去江南或主动切幕不会被拉回。观察两轮雪橇飞行与切灯连续性。记录室内及灯会帧率、触控响应、JPEG 解码时间、内部堆、PSRAM 和最低剩余内存。
4. 由用户在 Vibe Mode 配网。测试错误网络、断网重连、校时、城市天气，再在剧场设置页输入个人密钥。按[语音操作说明](direct.md)核实麦克风识别、长故事完整播报、停播、背景音乐恢复、账号清除与重启。不要在镜像或录制中输入密钥。
5. 按当前 OpenSpec 任务记录实测结果，再评估归档。此前的真机测试见[验证记录](verification.md)。
