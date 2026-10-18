# ESP1 Runtime Temperature Settings Implementation Plan

> **For agentic workers:** Use executing-plans task-by-task; track the steps below.

**Goal:** 按已审阅设计为 ESP1 增加四缸阈值配置，不改变告警生命周期。  
**Architecture:** 一个定长协议/双槽控制器、一个 Arduino Preferences/UDP 适配，主循环串行应用。引擎只开放四阈值更新。  
**Tech Stack:** C++17、Preferences、WiFiUDP、mbedTLS HMAC-SHA256；主机使用现有 CommonCrypto 桩。  
**Spec:** [设计](../specs/2026-10-18-esp1-runtime-temperature-settings-design.md)

## Global Constraints

- 请求/应答 104 字节；签名前 72 字节；四缸 1–4，半度 40–64 严格递增。
- `temp_cfg` 的 `slot_0`/`slot_1` 各 40 字节，CRC-32/ISO-HDLC 覆盖前 36 字节。
- 仅成功 Apply 更新 `last_successful_apply`；读和失败不改变它；精确重试在版本检查前。
- 独立私有头文件密钥，未配置关闭入口；RF 就绪后生成非零挑战，最多三次尝试。
- 仅 ESP1；不生成真实密钥、不启动服务、不发设备包、不刷写、不提交 Git。
- TZ 2026-10-18 明确要求严格按设计实现；本会话直接执行，按 workspace 规则复用当前工作树，保留既有文档修改和 .DS_Store。

## Review Focus

- Apply 成功应答丢失且穿插 Read：仍回放相同成功结果，零额外写入。
- 写成功但返回/读回失败：保留运行版本并锁写；重启能选择实际有效新槽。
- 未配置、全零、长度错误密钥与全零挑战：不开放网络入口。
- 活动 N3 和其他诊断状态：只重置变化缸的候选/恢复计时，不丢失事件。
- NVS 耗时跨越采样边界：刷新时钟，采样调度及外部快照用新时间。

## Task 1: Narrow engine update

Files: temperature_engine.hpp/.cpp; test/test_temperature_settings_engine.cpp.  
Interface: `TemperatureThresholds` 半度刻度及验证/策略赋值；`TemperatureEngine::update_thresholds`。

- [x] 写测试：N3 保留及新 N2 恢复、候选重置、同值不重置、无效值无副作用、诊断持续。
- [x] 执行 `sh test/run_temperature_settings.sh engine`，确认新接口缺失导致失败。
- [x] 实现只更新四阈值与恢复边界的方法，运行同命令通过。

## Task 2: Protocol and durable controller

Files: lib/temp_config/include/temp_config.hpp; lib/temp_config/src/temp_config.cpp; test/test_temp_config.cpp.  
Interfaces: Config=四条有固定 id 的 TemperatureThresholds；Storage=读取/写入定长记录；Controller::load/handle/set_challenge，Apply 回调同步运行配置。

- [x] 写合成报文与故障存储测试；`sh test/run_temperature_settings.sh core` 确认缺实现失败。
- [x] 实现逐字段编码、CRC/HMAC、双槽恢复、单成功 Apply 缓存、版本和故障锁写；同命令通过。

## Task 3: Arduino adapter and main integration

Files: temp_config_runtime.hpp/.cpp; 私有空占位 example；.gitignore；src/main.cpp；现有 LAN 主循环桩；专用运行桩及 runner；README。  
Interfaces: begin(Config, Apply, context, key bytes/length) 在 setup 加载；tick(now_ms) 主循环采样判断前调用；Apply 唯一入口更新 runtime_config 和四引擎。

- [x] 写真实适配主机测试（网络/NVS/RNG 边界替代）；运行 runtime 场景确认失败。
- [x] 实现 Preferences、单播 UDP、RF 后挑战生成与主循环接入；运行 runner 全部场景。
- [x] 运行 README 中温控、配置、通知、活动快照、汇总和 Tab5 直接消费方检查；`sh test/run_lan_receive.sh` 与 `sh test/run_water_query.sh`。
- [x] 只运行 `/Users/tristanzh/.platformio/penv/bin/pio run -e waveshare_esp32s3_n16r8`，记录 SHA-256、大小、入口关闭状态。
- [x] 检查 diff 与精简独立审阅，报告软件/构建证据及尚未执行的硬件阶段。

## 执行结果（2026-10-18）

- 已完成上述三项任务。新接口、协议控制器、运行适配和主循环测试均先观察缺失实现的失败，再实现通过。
- 最终 `sh test/run_temperature_settings.sh` 退出 0：引擎、协议/双槽、运行适配 normal/zero_rng/missing_key、真实主循环应用与采样边界全部通过。
- `sh test/run_lan_receive.sh`、`sh test/run_water_query.sh` 退出 0。README 中直接相关的六条主机编译运行命令通过：temperature_engine_tests、temperature_simulation_tests、config_tests、transport_contract_tests、heartbeat_contract_tests、daily_summary_tests；未运行无关云端/Web 测试。
- 独立只读审阅发现同版本有效槽冲突后允许写 v1 会在重启时被旧高版本槽覆盖。先复现失败，再将冲突状态锁写（结果 3）；不擦槽、不新增恢复流程。回归覆盖重启仍报告冲突。设计第 5 节同步记录此边界。
- 补充快速温变保留测试时，最初错误地把“稳定历史窗口刚完整”当成“恢复计时已满”；按现有算法和 30 秒采样修正测试时间线，未改动快速温变算法。
- 最终 `/Users/tristanzh/.platformio/penv/bin/pio run -e waveshare_esp32s3_n16r8` 退出 0，包含冲突锁写修复；RAM 59,544 字节，Flash 1,372,967 字节。首次完整构建只有已有 OneWire 的 #undef 警告，最终增量构建无新增警告。
- 固件文件 `.pio/build/waveshare_esp32s3_n16r8/firmware.bin`：1,373,376 字节；SHA-256 `1add64ded53e78c991fadf67a529d8bff9bd73b21ca477fb19345200d8402eaf`。构建日志 `.build/esp1-temp-config-build.log`，养水回归日志 `.build/esp1-temp-config-water-regression.log`。
- 私有配置密钥头文件未配置，使用全零示例，配置入口关闭。此镜像仅作编译验证，不能表示真机配置功能可用；含其他既有凭据的本地镜像不导出。
- `git diff --check` 通过；保留既有设计文档修改及未跟踪 .DS_Store，未提交或执行其他 Git 写操作。
- 最高证据阶段：主机测试 + ESP1 目标构建。未执行刷写、真实 UDP 配置、物理断电恢复、Bark/Tab5 现场验证或长时观察；未修改 Web、ESP2、ESP3、Agent13，未准备真实密钥。

## 软件包保存（2026-10-18）

TZ 随后授权生成并保存刷写软件包。已冻结为 `.build/releases/2026-10-18-esp1-temp-config-unconfigured.tar.gz`，保留密钥未配置/入口关闭状态，未刷写。文件清单、摘要和验证见[软件包记录](../../verification/2026-10-18-esp1-temp-config-package.md)。
