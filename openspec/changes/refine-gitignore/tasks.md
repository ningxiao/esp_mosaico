# Tasks

## 1. Git 忽略规则

- [x] 1.1 整理并补齐根 `.gitignore`；用 `git check-ignore --no-index` 验证生成物和凭据被忽略，源码、模板、默认配置和锁文件保持可见；用 `make spec-check` 验证规格。

## Verification

- `git check-ignore --no-index`：57 个应忽略路径和 24 个应保留路径均符合预期。
- `make spec-check`：8 个活动变更均通过严格验证。
- 模拟器、模型联调、目标编译和实机不涉及本次变更。
