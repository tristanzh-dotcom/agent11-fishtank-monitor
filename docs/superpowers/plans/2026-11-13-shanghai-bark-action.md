# Shanghai Bark Action Implementation Plan

**Goal:** 使保护通知清楚说明事件、动作确认程度与下一步。
**Architecture:** 在已有 runtime 增加纯格式化函数，由 main 的既有通知发送路径调用；只携带最近确认开关状态，不增加持久化或调度规则。
**Tech Stack:** C++17 / Arduino / existing Bark POST.
**Spec:** ../specs/2026-11-13-shanghai-bark-action-design.md

## Global Constraints
- 保护规则和通知调度不变；凭据不输出；当前离线测试结束前不重启ESP。
- 不提交或推送 Git。

## Review Focus
- OFF/ON 回读不能解释成物理触点验证。
- 离线不能解释成人为断电或当前仍为OFF。
- 当前温度已下降时不能声称当前超过30°C。
- 存储失败及复位待确认不能显示恢复成功。
- 重试发送不能改变事件含义；延迟时间明确。

## Task 1
- [x] 在 test/test_runtime.cpp 添加消息分类/结果真实性断言，观察失败。
- [x] 在 include/runtime.hpp、src/runtime.cpp 实现 format_protection_notice，src/main.cpp 仅接入格式和最后确认状态。
- [x] sh test/run_native.sh 预期 protection/runtime PASS；唯一目标 pio run -e esp_sh1 预期 SUCCESS。
- [x] 结束当前离线复位现场验证后，核对实时MCU，仅应用刷写并独立回读校验；核对真实保护通知的手机实际结果。

执行结果：本轮离线复位因上线出现unknown而未通过；未修改规则。随后MCU核对、应用刷写、独立校验成功。实际固件重启后保留锁存并发送真实保护通知（非合成测试），HTTP200；TZ随后回复“确认收到”。自查通知入口、结果与最近确认状态传递，未修改保护状态机和调度。
