# Proposal

## Why

用户希望在屏幕上横滑来遍历六幕，便于在没有键盘的主机上进入任一场景。

## What Changes

- 在主画面支持左滑下一幕、右滑上一幕，首尾相接。
- 保留原有轻触、自动剧情、手势镜头和控制面板交互。

## Capabilities

### New Capabilities

- `scene-swipe` 六幕双向滑动与手势隔离。

### Modified Capabilities

无。现有剧场仍在活动变更中。

## Impact

触及共享场景逻辑、浏览器指针和 LVGL 触控回调。无需服务或新硬件。
