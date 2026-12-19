# Design

## Context

根 `.gitignore` 为应用、SDK 和宿主工具提供共同规则。`Makefile` 将常规产物放入应用的构建目录及根 `artifacts/`，LVGL 脚本默认使用 `.tools/`。

## Goals / Non-Goals

**Goals:** 覆盖根目录、应用、SDK 和 LVGL 的约定构建目录，保留源码及共享配置的可见性。

**Non-Goals:** 不更改设备行为、构建脚本或发布检查。

## Decisions

- 只在已知构建入口下使用 `build/` 和 `build-*/`，避免原来的 `build*` 吞掉 `builder/` 和 `build_tools/`。
- 按用途分组，补齐 CMake、Ninja、Python 和系统生成的常见文件；保留 `.env.example` 例外以及原有凭据、固件和媒体规则。

## Risks / Trade-offs

- 自定义构建名需遵循上述约定或由开发者自行排除；共享规则不泛化到任意 `build` 前缀。
