# ESP-SH1 Implementation Plan

> 执行方式为当前任务内实现，独立的固件与云端代码可分别完成，最后进行统一代码审查。

**Goal** 实现上海独立温度监控、30°C 关断锁存、离线超时复位、独立 Bark 与手机只读查询。

**Architecture** 新建相邻的 agent11-fishtank-shanghai 固件工程，复用 ESP3 告警及 ESP2 BASICR4 编解码，使用 ESP1 心跳合同。现有 SCF 增加固定 esp-sh1 配置及独立令牌与通知路由。

**Tech Stack** Arduino ESP32-C3、C++17、PlatformIO、现有 Node SCF。

**Spec** ../specs/2026-11-12-shanghai-tank-temperature-design.md，第 4、8、10.4 节为当前行为。

## Global Constraints

- T > 30°C 立即关断，温度自动恢复次数 0。
- 高温保持中目标连续离线严格超过 600 秒再上线，才产生一次复位请求。
- 自身断网、重启、未知状态或超过 90 秒观测间断清除候选。
- 新有效 T ≤ 30°C、可信开关及可靠存储才允许单次 ON，重启 OFF 等待新请求。
- GPIO4，10 秒采样，30 秒告警评估，5 分钟正常上传。
- 每个 loop 最多一个有界网络适配调用，重试退避并保留通知及心跳机会。
- 私有配置使用忽略头文件，代码及测试使用占位配置或合成密钥。

## Review Focus

- ON 成功但最后落盘失败后的重启对账。
- 观测未知、自己的网络失效及分段离线错误累计。
- 复位资格因持久化失败或新超温被撤销后的迟到结果。
- 控制重试导致温度采样、Bark 和心跳饥饿。
- 上海配置缺失及交叉认证破坏北京既有入口。

## Task 1 上海固件

Files 位于 /Users/tristanzh/agent/agent11-fishtank-shanghai，控制器与记录校验使用 protection.hpp/.cpp，Arduino 运行入口 main.cpp，适配器沿用现有客户端，主机检查位于 test/run_native.sh。

Interfaces 新控制器使用时间、有效温度、局域网可用性、RelayState 输入，输出关断/单次恢复请求及保护阶段。运行适配负责保存确认与真实回读。云端载荷 device_id 为 esp-sh1，main_c 为探头温度，sump_c 为 null。

- [x] 先写控制行为失败测试并观察失败。
- [x] 实现最小保护控制器、阶段记录与失败恢复，覆盖严格边界、计时连续性及重启。
- [x] 复用单探头告警及 pending，集成 BASICR4 有界发现/控制、私有配置、Bark 与签名心跳。
- [x] 对实际控制器、协议与适配器执行定向主机检查，构建唯一 esp_sh1 目标。真实设备链路属于现场阶段。

## Task 2 固定两设备云端

Files 仅限现有 cloud/tencent-scf，修改配置、读取、分发、离线通知及对应测试和配置说明。

Interfaces 保留北京 esp1/tank01 路径，新增 /api/v1/devices/esp-sh1/temperature-summary。上海单独设备密钥、只读令牌、Bark Key，状态对象 devices/esp-sh1/state.json。

- [x] 先运行新增失败用例，覆盖上海上传/读取/通知与交叉拒绝。
- [x] 实现独立上海字段及惰性校验，上海配置缺失或非法时北京有效入口可用。
- [x] 定向运行所有实际受影响的配置、读取、分发及离线通知消费者测试。

## Task 3 核验与交付

- [x] 审查新固件真实入口和云端改动，修复可复现的重要问题。
- [x] 记录定向主机检查、云端测试及唯一目标构建结果。
- [x] 交付私有配置模板、上海快捷指令使用说明及明确的软件证据边界。

核验结果见 [2026-11-13 软件记录](../../verification/2026-11-13-esp-sh1-software.md)。

## 执行裁决

按工作区治理在当前拥有方工作，新固件使用独立相邻目录。当前授权为代码实现及最小必要软件检查，设备身份/凭据、刷写、云端发布和真实负载验收为后续阶段。最终提交与推送按工作区 Git 路径处理。
