# ESP32-S31 直连智谱

`sdk/ms_direct` 是主机版 IDEA 可复用的 ESP-IDF 组件。运行时 ESP-Mosaico 通过 HTTPS 直连智谱开放平台。没有电脑、没有外置灯板也不影响设备侧连接。未配网、无凭据、时钟尚未同步或服务超时，均应保留离线剧场。

## 用户设置

以下为标准手输版的行为。[个人自用版](daily.md)有独立的存储、清除和重启规则。

1. 在 Vibe Mode 配置 Wi-Fi。组件调用模板的 [app_config_load_wifi](https://github.com/esp-mosaico/esp-mosaico-utils/blob/6dd96954673960832a04c0d0b315a72cff4a69e6/mosaico-tools/templates/hello_world/components/app_config/README.md)，只读 `wifi_ssid` 和 `wifi_password`。换网络或忘记网络应回到系统设置。
2. 在智谱控制台准备自己的[模型标准 API Key](https://docs.bigmodel.cn/cn/guide/start/quick-start)，只授权自己信任的设备会话。无需输入登录密码。语音与推理按该账号的模型权限及用量计费。
3. 在设备上点「设置 → 输入智谱密钥」。用 `ABC`、`abc`、`#+=` 切换键盘，`Del` 删除一位。面板只显示字符数，最多 256 个非空格可打印 ASCII 字符。`Use key` 只检查格式并保存到当前会话，服务端鉴权由首次真实请求完成。`Cancel` 放弃输入。`Clear key` 清除当前会话及草稿，重启也会清除。切勿在第三方可见的屏幕镜像、直播或录屏期间输入。
4. 长按说话才会提交录音供智谱转写。转写文本或预设提问连同角色设定提交给对话模型。圣诞信箱的「回答播报」每次启动默认开启，开启时会将有效回答正文发给智谱合成。文字提问也可以听回信，不需要打开麦克风。点短回信或长信的「停止播报」可停止朗读，也可关闭「回答播报」只看文字。音量为零时跳过新合成。已发出的调用仍可能计费。组件不保留会话历史。清除密钥无法撤回此前已经发出的请求。如需彻底撤销凭据，请到智谱控制台撤销。

Wi-Fi 的系统共享信息可被其他 IDEA 读取。不要在该区域填写长期 API Key。标准版和调试版仅使用临时密钥。仅[个人自用版](daily.md)允许用户在设备上自设四位数字 PIN 后，将智谱密钥加密保存在应用 NVS 中。应用不保存 Wi-Fi、录音或对话。开发机的 `.env` 只供本地工具使用。禁止将其展开成 C 宏或 sdkconfig。密钥面板在退出时清空草稿，网络层在会话更改时放弃旧请求的后续处理。TLS 库临时缓冲及异常转储可能包含运行时数据，任何原始转储都应留在本地。官方 Vibe Mode 联网时，系统日志和 Gateway 的本地缓存可能含 Wi-Fi 名称。分享诊断数据前只导出必要的计时字段，并检查脱敏。

### 在主机上听故事和发语音指令

- **听故事**。轻点底栏中央的金色麦克风，确认「回答播报」已开启且音量非零，点「听一段这里的故事」。故事取材于提交时所在的一幕，目标为 110–145 字，整篇只请求一次合成。讲故事不会触发设备动作。
- **读信与停播**。超过两行的回答会打开「圣诞来信」，可上下滑动阅读全文。点「停止播报」保留文字，点「收好来信」返回。直接关闭来信也会停播。合成失败仍可读信，断网时可以继续手动切幕。
- **语音切幕**。长按屏幕上的金色麦克风或机身 AI 键，看到「正在听」后说「带我去江南灯会」，松开发送，最长录音 15 秒。观察能否切幕并听到回复。说「我想看烟花」时，烟花播放一轮约 5 秒后自动回屋。验收只需记录动作、声音和耗时，无需保存音频或转写。

### 个人自用版与调试版的 USB 导入

接好可信 USB 数据线，在 Mac 访达中双击项目根目录的 [导入智谱.command](../导入智谱.command)，或在项目根运行 `make session-key`。两种操作使用相同的设备核验和一次性加密导入。导入只写入本次会话内存，成功后可拔线。导入本身不调用模型，实际使用可能计费。

- **个人自用版**。需要持久保存时，在主机上点「设置 → 设置口令并保存」，输入四位数字 PIN，点「下一步」，原样再输一次并点「保存」。开头的零也算一位。保存成功后，每次重启需在「解锁智谱」中输入 PIN 并点「解锁」。忘记 PIN 或要换密钥时，点「清除密钥」，确认成功后重新导入。请勿将 PIN 发到聊天中。四位 PIN 仅防日常误用，完整加密记录被复制后无法保障安全，详见[本地保护范围](daily.md)。
- **调试版**。设置页显示「智谱密钥已设置 · 重启后清除」。如需更换，在主机设置中选择「更换或清除智谱密钥 → Clear key」，退出键盘，再导入。
- **会话查询**。运行 `.tools/iris/bin/python scripts/session_run.py --status`，只返回当前会话是否有可用密钥。个人版锁定时与未导入时显示相同。保存和解锁状态请在设备上确认。
- **安装记录**。按[官方验收流程](esp.md)安装后，保留 `artifacts/hardware/session/app-install.json` 中的成功安装回执和配套 ELF。工具只匹配个人自用版的 `.tools/daily/projects/christmas_ai` 和调试版的 `.tools/session/projects/christmas_ai`。调试版用 `make session-bundle` 构建。开发中可用 `make session-preview` 将调试候选包写到独立的 `.tools/session-preview/projects/christmas_ai/build/`，避免覆盖已装版本的 ELF。仅原调试版可在缺少回执时用 `.tools/iris/bin/python scripts/session_run.py --device-id <设备ID> --import-key` 明确选定目标。不要把密钥或 PIN 填在命令中。
- 工具要求当前用户持有且权限为 600 的 `.env`。导入仅选取 `GLM_API_KEY`。应用调试通道仅 USB，禁用 Iris TCP、串口及 USB Serial/JTAG，Wi-Fi 仍供智谱和天气使用。设备端仅接受空会话，个人自用版已有保存记录或存储异常时也会拒绝导入。USB 没有回读密钥的命令，密钥不会写入 Vibe Mode 共享区。常规版不注册此服务，市场检查拒绝带该标记的镜像。
- 使用官方 CLI 和设备显式标识核验 USB、运行固件、启动标识、调试会话。临时 P-256 密钥协商配合 ConcatKDF-SHA256、AES-256-GCM，一次性挑战 60 秒内有效。密文绑定本次设备、启动、连接及双方临时公钥。官方 CLI 参数可能留存密文或公钥。导入结果不明时先查状态，工具不会自动重复写入。
- **仅在自己控制的电脑和主机间使用。** USB 身份检查依赖可信的本机和物理连接，不提供独立硬件认证。可操作 USB 的人能向空会话写入自己的密钥。主机转交别人前请清除密钥，在智谱控制台撤销，再重启并换回常规版。不要把个人自用包或调试包上传市场。

## 应用接入

根 CMakeLists 把 `sdk/ms_direct` 和官方模板的 `components/app_config` 放入 `EXTRA_COMPONENT_DIRS`，应用在 `PRIV_REQUIRES` 中添加 `ms_direct`。示例见 [christmas_ai](../projects/christmas_ai/CMakeLists.txt)。启用 ESP-IDF 证书包和 HTTPS，开启 LVGL Button Matrix 及 Label 控件。发布固件应限制到 INFO 或更低日志级别，防止底层调试日志输出请求头。

- [ms_direct.h](../sdk/ms_direct/include/ms_direct.h) 的 `ms_direct_start()` 由 app_main 在 NVS 及 Recovery 就绪后调用。它拥有本次启动的 STA 和 SNTP，不应同时启动第二个 Wi-Fi 管理器。读不到配置时直接返回错误，保留界面并引导用户去 Vibe Mode。成功仅代表已启动，连接与授时异步进行。密码只交给 RAM 模式的 STA，掉线后按 1、2、4、8、16、32 秒退避，之后每 32 秒继续尝试。首次获 IP 后向 ntp.aliyun.com 对时。
- `ms_direct_online()` 表示 STA 已获 IP。`ms_direct_has_key()` 表示已输入密钥。`ms_direct_ready()` 还要求本地时间已达合理范围，无法保证外网可达或密钥被接受。TLS 使用证书包校验服务器，带凭据的请求仅允许发送到智谱固定地址，禁用自动重定向。
- [ms_keypad.h](../sdk/ms_direct/include/ms_keypad.h) 中的 `ms_keypad_open()` 和 `ms_keypad_is_open()` 仅限 LVGL 线程。面板使用顶层，打开时应用需要暂停实体快捷键。自定义输入组件可用 `ms_direct_set_key()`，使用后自行清空调用方临时缓冲。无需也没有读取明文凭据的 UI 接口。
- 所有模型和天气调用均为同步接口。由单独工作任务按顺序调用，建议从 12 KiB 栈开始实测。避免在 LVGL、定时器、事件回调或中断中运行。请求读写缓冲 2 KiB。网络 I/O 超时配置 18 秒，循环在 90 秒预算检查点退出。没有自动重试付费请求。成功时返回 `ESP_OK`，失败时忽略输出并恢复音频和画面。鉴权或日志策略拒绝返回 `ESP_ERR_NOT_ALLOWED`，限流返回 `ESP_ERR_NOT_FINISHED`，截断、非法动作或数据类型错误返回 `ESP_ERR_INVALID_RESPONSE`。

| 调用 | 模型或服务 | 数据约定 |
|---|---|---|
| `ms_direct_prompt` | glm-4.7-flash 或 glm-5.3-flash | 单轮通用文本，reasoning 为 true 时走深度推理。系统和用户输入分别限 2048、1024 字节，仅返回最终正文 |
| `ms_direct_chat` | glm-4-flash-250414 | 剧场专用。普通指令要求 JSON 短回复（提示为 80 字以内），动作名称及参数由 SDK 和场景控制器复验。以「请讲一个发生在」开头且包含「故事」的请求走故事模式，动作固定为 `noop`，超过 145 字（含标点）拒绝整条回复 |
| `ms_direct_asr` | glm-asr-2512 | 传入 16 kHz 单声道有符号 16 位 PCM，长度单位是采样点。最长 15 秒，封装 WAV 分段上传，无需复制整段录音 |
| `ms_direct_tts_voice` / `ms_direct_tts` | glm-tts | 剧场指定 `MS_DIRECT_VOICE_XIAOCHEN`（小陈）。旧接口保留 tongtong。非 SSE，按 HTTP 数据块回调 24 kHz 单声道 PCM。回调须在返回前处理或复制数据。返回非 ESP_OK 可停止播放 |
| `ms_direct_weather` | Open-Meteo | 应用获得用户同意后才发送经纬度。返回摄氏度、天气代码、昼夜，不携带 GLM 密钥。显示数据请标注来源 |

JSON 响应上限 8192 字节，包含模型返回的全部字段。TTS 最长接收 60 秒音频。故事超限或网络失败均不自动重试。

## 模拟器播报

浏览器点「讲个雪夜故事」可听当前一幕的本地剧本，联网模式则请求 110–145 字的场景故事。模拟服务拒绝超过 220 字的故事，设备端的 145 字上限需另测。浏览器「设置 → 回答语音播报」独立于联网开关。演示模式只选择系统标记为本机的普通话语音，优先 Grandpa。没有合适的音色时，macOS 可通过本机 `/preview` 使用 `say` 合成固定剧本，临时 WAV 随即删除，内存只缓存最近六条。其他环境或播放失败时可阅读文字。联网后才向 `/tts` 请求 WAV，默认 `xiaochen`，可在本机 .env 覆盖 `GLM_TTS_VOICE`。设备使用独立的 PCM 通道。

## 验证

在仓库根运行 `python3 sdk/ms_direct/tests/test_host.py`。无 ESP 依赖时校验密钥格式、有限动作及 WAV 头。应用完成 IDF reconfigure 后，用缓存的同版 cJSON 加测模拟请求，覆盖故事长度 110、145、146 字的边界、错误、超时、中文和转义、越界拒绝、TTS 停止和天气响应。测试不会读 `.env`、调用外部服务或写入设备。

此前标准版首次上板已从 Vibe Mode 读取配置并获得 IP。个人调试版实测加密导入成功，操作者确认「送一句祝福」文字正常且整句播报清晰。后续应覆盖未配网、密码错误、获取 IP 但未授时、错误密钥、录音与合成中断、清除授权后再次调用，以及掉线后本地剧场仍可操作。先用短语验证 ASR 音量与 TTS 采样率，再测并行播放时的内存和帧率。最新实测范围见[验证记录](verification.md)。

参考 [对话补全](https://docs.bigmodel.cn/api-reference/模型-api/对话补全)、[语音识别](https://docs.bigmodel.cn/api-reference/模型-api/语音转文本)、[语音合成](https://docs.bigmodel.cn/cn/guide/models/sound-and-video/glm-tts) 及 [Open-Meteo](https://open-meteo.com/en/docs)。
