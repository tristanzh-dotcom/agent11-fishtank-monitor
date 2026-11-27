# ESP-SH1 本地软件核验

日期为 2026-11-13。TZ 授权严格按最新设计实施并完成最小量测试。本次最高证据阶段为本地定向主机检查、云端直接合同回归及唯一 ESP32-C3 目标构建。

## 交付范围

- 新固件工程位于 `/Users/tristanzh/agent/agent11-fishtank-shanghai`，包含 GPIO4 单探头采样、北京 N2/N3 告警复用、BASICR4 加密局域网读写、保护阶段校验记录、Bark 和签名心跳。
- 保护使用有效 T > 30°C 关断锁存，温度自动恢复次数为 0。高温保持中连续合格离线严格超过 600 秒后重新上线，取得上线后的新温度并核验可靠状态，至多发送一次 ON。
- 自身断网、重启、未知状态和超过 90 秒观测间断清除离线候选。已消费的 ON 资格通过回读结算，重启实际 OFF 等待新的复位流程。
- 现有 `cloud/tencent-scf` 增加固定 esp-sh1 身份、独立凭据和状态对象、上海温度摘要及离线通知。私有配置模板和“上海查询”快捷指令步骤位于新固件 README 与云端 README。
- 复用已有温度告警、待发消息、心跳序列化及失败退避。云端范围固定为北京与上海两项配置。

## 检查范围与结果

验证按直接合同及消费者选择 Level 2。固件为新 C3 目标，云端涉及固定设备鉴权和路由，选择受影响的配置、入口、摘要、心跳、COS 及离线消费者。测试使用合成身份和密钥，结果表达软件合同。

在新固件工程执行以下检查。

```sh
sh test/run_native.sh
sh test/run_basicr4.sh
sh test/run_bounded_tls.sh
sh test/run_bounded_lan.sh
```

| 检查 | 结果 | 直接覆盖 |
| --- | --- | --- |
| protection-test | PASS | 严格温限、零次温度恢复、600 秒边界、离线连续性、新采样、单次 ON、探头故障、阶段记录与重启、存储失败及恢复 |
| runtime-test | PASS | 首次 OFF 与回读优先、失败时通知/心跳轮转、真实温度告警和 pending、摘要、实际共享心跳序列化 |
| BASICR4 | 44 checks，0 failures | 真实编解码、身份/密钥和畸形协议输入、重复字段、嵌入 NUL 及截断拒绝 |
| HTTPS 适配器 | 25 checks，0 failures | 异步 DNS、迟到回调、网络变更失效、CA/主机名路径、总预算及持续数据轨迹 |
| LAN 适配器 | 15 checks，0 failures | 字面 IP、连接/持续收发总预算、4096 字节上限及 HTTP 清理路径 |

开发期间先观察到保护状态机、新采样复位和异常温度心跳的预期失败，再修正实现。BASICR4 协议基线先出现 6 项失败，后续嵌入 NUL 回归先出现 3 项失败。HTTPS 预算基线先出现 13 项失败，IP 连接入口另出现 1 项失败。LAN 预算基线先出现 11 项失败，SDK 清理回归另出现 1 项失败，以上均在修正后通过对应检查。

协议检查从 GitHub 下载公开 cJSON v1.7.18 源文件，核对固定 SHA-256 后编译，与固件 SDK 版本对应。该请求仅发送公开文件 URL。适配器使用实际生产源码及窄 SDK 替身，设备上的 DNS、证书和真实总耗时属于现场证据。

在 `cloud/tencent-scf` 执行以下直接消费者检查。

```sh
node --test test/runtime_config.test.mjs test/state_read_handler.test.mjs test/bark_notifier.test.mjs test/scf_runtime.test.mjs test/shanghai_runtime.test.mjs test/entrypoints.test.mjs test/heartbeat_contract.test.mjs test/heartbeat_handler.test.mjs test/offline_checker.test.mjs test/cos_state_store.test.mjs
```

结果为 65 tests，65 pass，0 fail。新增上海用例最初为 0/8，配置和入口测试也先出现预期失败。覆盖两地合法上传、交叉签名和令牌拒绝、北京兼容路径、独立状态及通知收件、方法/路径校验、上海配置异常时北京服务、单设备失败隔离。

随后补齐上海与北京 Bark key 重复拒绝，两项回归先失败，修正后执行以下直接检查，14 tests，14 pass，0 fail。这 14 项包含在前述消费者集合内。

```sh
node --test test/runtime_config.test.mjs test/shanghai_runtime.test.mjs
```

## 唯一目标构建

在新固件工程执行以下命令，退出码为 0，最终输出 SUCCESS。

```sh
PLATFORMIO_SETTING_ENABLE_TELEMETRY=no /Users/tristanzh/.platformio/penv/bin/pio run -e esp_sh1 > .build/build.log 2>&1
```

| 项目 | 结果 |
| --- | --- |
| 目标 | esp_sh1，esp32-c3-devkitm-1，pioarduino 55.03.36 |
| RAM | 40,108 / 327,680 bytes，12.2% |
| Flash | 1,090,086 / 1,310,720 bytes，83.2% |
| firmware.bin | 1,121,968 bytes |
| SHA-256 | `27e953f9a1e62e607c9ea0b85314805c6cc2b42794f4dfb79babf4ccb884f1a2` |

实际 C3 编译发现主机与目标的 uint32_t 类型差异，以及 HTTPClient POST 的参数类型差异，已按 SDK 接口修正。首次依赖编译出现 OneWire.cpp 第 599、600 行的上游 `#undef` 警告，依赖源码保持原版本。最终增量构建成功。

## 审查后修正

- 合格重新上线后立即取得新温度，解决旧采样授予复位资格的问题。
- 记录 ESP 自身断开连接、失去 IP 与停止事件，清除同步操作期间短暂断网留下的离线候选。
- 温度与探头 Bark 附带当前保护、开关状态及最近确认时间。
- 对照实际 SDK 补齐 DNS、HTTPS 与 LAN 的整体预算，封闭 HTTP 清理中持续排空的路径。发现等待参数为 1 秒，LAN HTTP 总预算为 4 秒，HTTPS 总预算为 5 秒，真实运行耗时待现场测量。
- 最终只读代码复核未发现尚存的 Critical 或 Important。

## 实现细节与后续证据

既有云端数值温度合同允许 -20–60°C，DS18B20 的原始有效测量范围更宽。本轮选择超出该云端范围时上传数值 null，同时在摘要、告警与本地保护中保留原始测量，避免整个心跳被拒绝。对应真实序列化回归已通过。

本地私有配置状态为 placeholder，`include/secrets.hpp` 尚未建立。构建使用空模板，真实设备身份、探头 ROM、BASICR4 凭据、上海收件配置及证书按设备配置阶段核对。

设备刷写、云函数发布、真实负载关断/复位、BASICR4 上电策略、上海家人 Bark 收件、手机快捷指令与北京/上海现场运行仍待验收。软件预算与主机故障轨迹所提供的证据覆盖实现合同，实际最大采样间隔及物理响应时间需要设备测量。

本轮未触发全量回归或全设备构建条件，定向检查已覆盖实际改动及已识别的直接消费者。
