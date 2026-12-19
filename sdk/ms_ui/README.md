# ms_ui

给 480 × 480 小屏提供 LVGL 9 控件和网页共用的图标、颜色与尺寸。应用负责触摸回调、文字、设备状态和联网。组件本身不需要媒体、账户或系统权限。

## 接入另一个 IDEA

在本仓库根目录运行一次 `make tools`。在 IDEA 的顶层 CMake 文件引入 IDF 前添加组件目录，在使用控件的组件内声明依赖。

```cmake
# projects/<idea>/CMakeLists.txt
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../sdk/ms_ui")

# projects/<idea>/main/CMakeLists.txt
idf_component_register(SRCS "main.c" PRIV_REQUIRES ms_ui)
```

创建控件时，胶囊与主按钮传左上角坐标，圆形按键传中心坐标。坐标均相对父对象的内容区，带 1 px 边框的父对象两侧各扣 1 px。

```c
#include "ms_ui.h"

static lv_obj_t *make_voice_key(lv_obj_t *screen, lv_event_cb_t on_tap)
{
    lv_obj_t *key = ms_ui_key(screen, 240, 416, MS_UI_SIZE_MIC,
                              &ms_ui_icon_mic, true);
    lv_obj_add_event_cb(key, on_tap, LV_EVENT_SHORT_CLICKED, NULL);
    return key;
}
```

- 在 LVGL 线程用 `ms_ui_recording(key, active)` 切换录音指示。结束、取消或失去触点时传入 `false`。
- 用 `ms_ui_pill` 创建胶囊。纯展示用途应移除 `LV_OBJ_FLAG_CLICKABLE`。用 `ms_ui_icon` 放置装饰，图标不会拦截点击。
- 用 `ms_ui_primary` 创建带标题的金色按钮。传入覆盖所需字符的字体。用 `ms_ui_set_title` 更新文字，保留标题为最后一个子对象。

## 资源与验证

浏览器先加载 [theme.js](theme.js)，再读取 `msUI.icons`、`msUI.colors` 和 `msUI.sizes`。设计尺寸按容器宽度除以 480 等比缩放。设备与桌面 LVGL 在配置时用同一份主题生成 A8 图标和 RGB565A8 渐变底图，写在各自构建目录，播放时不解析 SVG。完整源数据 43,313 字节，生成器将上限设为 48 KiB。链接器可移除未使用的图标。

运行 `node sdk/ms_ui/generate.cjs --check` 检查边界、透明通道和体积。完成剧场标准版构建后，`make lvgl-check` 会在 `artifacts/lvgl/` 生成 `ui-cabin.png`、`ui-jiangnan.png` 等对照图。布局与点击断言见[模拟用例](../../tools/lvgl/test_controls.h)。`make perf-check` 测试模拟回调耗时和局部刷新。
