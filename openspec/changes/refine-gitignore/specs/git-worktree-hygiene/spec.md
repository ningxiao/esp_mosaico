# Spec Delta

## Purpose

让 Git 状态清楚反映需要评审的改动，避免误加入本机构建产物、私有配置和参考素材，同时确保其他开发者能获得重建应用所需的源码、默认配置与依赖锁文件。

## ADDED Requirements

### Requirement: 忽略本地生成物与私有文件
工作区的 Git 规则 SHALL 忽略约定的构建目录、构建工具生成文件、依赖缓存、私有配置以及本地参考素材和固件包。

#### Scenario: 检查构建与本地文件
- **WHEN** 构建或工具在工作区生成构建目录、缓存、日志或固件包，或开发者创建私有 `.env`
- **THEN** 这些未跟踪路径不会显示为待加入版本库的文件

### Requirement: 保留源码与共享配置
工作区的 Git 规则 SHALL 保留源码、依赖锁文件、`sdkconfig` 默认配置和 `.env.example` 的可见性。

#### Scenario: 检查同前缀源码与默认配置
- **WHEN** 应用或 SDK 下出现 `builder/` 或 `build_tools/`，或更新依赖锁文件、默认配置及环境变量模板
- **THEN** Git 不会因这些忽略规则而隐藏相应改动
