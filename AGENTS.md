# ESP-Mosaico 工作约定

本仓库供 Codex 与人共同开发 IDEA。默认用简体中文协作。所有开发任务都由 OpenSpec 管理，包含修复、素材、工具脚本和发布变更。

## 开始任务

1. 在仓库根运行 `npm run spec -- list --json` 查看变更。若依赖缺失先执行 `make tools`。仅使用本仓库锁定的 OpenSpec。
2. 复用匹配的活动变更，或先用 `openspec-propose` 形成提案、需求、设计和任务。新增范围先更新规格和任务，再开始编码。不要覆盖其他人的改动。
3. 使用 `openspec-apply-change` 实施。阅读 `npm run spec -- instructions apply --change <name> --json` 给出的文件，做完并验证一个任务就勾选一项。跨项目共用能力放 `sdk/`，各 IDEA 放 `projects/<name>/`。
4. 提交前运行 `make check`。影响设备时加跑 `make bundle` 和 `make lvgl-check`。把证据、未测项和已知限制写入变更或验证记录。模拟器、真实云服务、编译、实机分开报告。仍待真机验证时保留活动变更。

## 开发与设备

- 快速预览用 `make sim`。浏览器和 ESP 共用 `core/`。修改状态字段时同步 Python 映射和测试。设备界面由 `main/` 实现，在 `tools/lvgl/` 中用原 LVGL 回调验证。
- 官方工具放在忽略的 `.tools/`。不要直接修改其中的副本。要升级，修改锁定版本并复验子模块、模拟器和打包。官方技能通过 `.agents/skills/` 相对链接加载。安装后按任务选择，遵循 [ESP 环境说明](docs/esp.md)。
- 设备端必须支持离线运行，不能依赖电脑中转。模型回复只允许经过参数校验的本地动作。联网、录音和播放不得阻塞 LVGL。没有扩展板时使用屏内 16×16 点阵。
- 当前阶段仅模拟和构建。没有明确授权，不连接或写入真机、不调用计费模型、不上传素材或固件。实机操作遵循锁定的 Vibe 工作区设备技能与官方工具，核实设备及 Recovery，禁止直接采用 IDF 输出里的通用刷机命令。

## 配置与发布

- 私有配置仅存根目录 `.env`，权限 600。禁止打印、source、读取到对话、导出到命令行或写进 C 宏、sdkconfig、静态资源、日志、测试快照及发布物。只用 `make env-check` 检查状态，测试用虚构值。
- 正式用户在 Vibe Mode 自行配网，在会话内自行输入智谱密钥。不要把个人密钥放进多个 IDEA 可读的系统共享设置。
- `irisfws/`、`artifacts/`、`build/` 和含参考画面的演示只在本地使用。发布必须替换或取得素材许可并复核来源，通过 `make release-check PACKAGE=路径` 与官方市场验证。禁止拿 `--local` 代替发布检查。
