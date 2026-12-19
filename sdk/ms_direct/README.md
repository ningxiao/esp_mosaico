# ms_direct

设备侧 Wi-Fi、SNTP、临时授权、智谱对话与语音、天气查询组件。仅在 LVGL 线程打开密钥面板。模型调用会阻塞，须由独立工作任务串行执行。未配置或调用失败时保留离线 UI。

- [设备设置、隐私、错误及接入约定](../../docs/direct.md)
- [公共服务接口](include/ms_direct.h)
- [LVGL 密钥面板](include/ms_keypad.h)
- [本地离线测试](tests/test_host.py)
