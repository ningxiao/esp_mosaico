# Proposal

## Why

根目录与 LVGL 手动构建的产物可能出现在 Git 未跟踪列表里；应用和 SDK 的 `build*` 则会误忽略同前缀的源码目录。

## What Changes

- 按用途整理根 `.gitignore`，补齐构建、缓存和本地工具产物规则。
- 将构建目录限制为约定的名称，保留现有凭据、参考素材和输出包的忽略策略。

## Capabilities

### New Capabilities

- `git-worktree-hygiene`: 本地生成物与可版本化文件的 Git 可见性。

### Modified Capabilities

无。

## Impact

仅影响工作区的 Git 忽略规则，不改变应用、依赖或发布校验行为。
