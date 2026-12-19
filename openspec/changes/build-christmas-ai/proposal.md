# Proposal

## Why

让只有 ESP-Mosaico 主机的用户离线体验五幕圣诞剧场，联网后用自己的智谱账号语音点灯、切换场景、收听祝福。让 Codex 在没有硬件和密钥时也能验证公共组件与交互。

## What Changes

- 在当前仓库锁定乐鑫工作区、OpenSpec 和开发脚本，模拟器先行。
- 以本地参考包制作可重复构建的动画预览，增加原创节日素材。
- 为多 IDEA 提供配网状态、凭据管理、模型直连与安全的场景控制。
- 为个人标准版调试主机提供一键加密导入当前会话的工具，避免在触屏长键盘逐字输入。用户版维持自填凭据。

## Capabilities

### New Capabilities

- `workspace`：可复现开发、测试与发布边界。
- `winter-theater`：五幕动画、屏内点阵、灯光、八音盒。
- `direct-ai`：可选联网、设置与 GLM 直连。

### Modified Capabilities

无。

## Impact

新增 projects/christmas_ai、sdk、工具和本地预览。用户已同意标准版实机验收、仅更新标准版应用、加密导入本次会话和手动测试语音。禁止持久保存密钥、上传市场或更新摄像头版主机。自动测试完全离线。
