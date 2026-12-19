# Spec Delta

## Purpose

让开发者在新机器上可重建工具环境，在没有外设及模型账号的情况下运行检查，并确保调试配置与参考素材不会随应用意外公开。

## ADDED Requirements

### Requirement: 工程验证
工作区 SHALL 为 Codex 提供固定版本、OpenSpec、模拟入口和独立的固件构建入口。

#### Scenario: 无实机检查
- **WHEN** 未连接设备且未配置私人凭据
- **THEN** 开发者仍能检查规格、运行预览和自动测试

### Requirement: 发布隔离
发布检查 MUST 拒绝开发密钥与未经授权的参考资源。

#### Scenario: 参考版
- **WHEN** 使用本地市场动画执行发布检查
- **THEN** 阻止发布并解释原因

#### Scenario: 调试凭据入口
- **WHEN** 发布检查发现专用于 USB 会话导入的调试固件标记
- **THEN** 拒绝发布，即使没有引用任何本地参考素材
