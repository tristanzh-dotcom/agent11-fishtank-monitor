# 三台 ESP 动态温度配置与 Web 联调交接

收工时间：2026-10-18，Asia/Tokyo。权威归档根为 ESP1 主仓，不是本聊天默认的 Agent13 目录。

### ☀️ 次日启动胶囊 (Boot Prompt)

```text
请静默读取并完全理解 `/Users/tristanzh/agent/agent11-fishtank-monitor/HANDOVER_three_esp_runtime_settings_20261018.md`。
“静默读取”指不要逐段复述全文，只需精准提炼核心卡点、下一步行动和需要 TZ 确认的事项。

1. 将逻辑分支锁定为【三台ESP动态温度配置验收】，第一句话使用标题“# 三台ESP动态温度配置验收 工作流重启”。
2. 在执行任何操作前，简要复述核心卡点与下一步行动。以本地交接文档最终文本为准，尊重 TZ 的人工修改。
3. 只有确实存在需要 TZ 裁决的未决事项时才提出，不追加固定确认句。
4. 在收到 TZ 明确授权前，仅允许只读读取指定 handover 及确定权威项目根必需的 AGENTS.md；不得修改文件、运行测试/构建/服务、调用外部系统、操作硬件或执行 Git 写入。
```

## 1. 项目上下文与当前结论

主根：`/Users/tristanzh/agent/agent11-fishtank-monitor`。

目标：Web3000 可读取和显式应用六缸告警阈值；ESP2 允许仅对正在养水的当前轮修改目标并安排 Bark 提示。复用现有服务、协议、告警与控制逻辑，不扩出新框架。

**截至本次收工，ESP1/2/3 真实配置密钥固件均已刷写并独立读回校验，正式 Web 已启用配置入口；三台读取、同值应用、再读取确认通过。全部物理功能和长期验收尚未完成。**

关联拥有方（本次收工没有越界扫描其当前 Git 状态）：

| 范围 | 根目录 |
|---|---|
| ESP1、统一发布验证 | `/Users/tristanzh/agent/agent11-fishtank-monitor` |
| ESP2、异形缸及养水 | `/Users/tristanzh/agent/agent11-fishtank-extension` |
| ESP3、水草缸 | `/Users/tristanzh/agent/agent11-fishtank-grass` |
| Web 鱼缸域 | `/Users/tristanzh/agent/home-platform/tab5-web` |
| Web3000 服务集成 | `/Users/tristanzh/agent/web` |

不在本次业务边界内：Agent13 提醒逻辑、SmartLight 固件、Tab5 固件、其他 Agent 产品。没有为了本次验收操纵真实加热器或气泵，也没有批量实发 Bark。

## 2. 今日完成事项与文件证据

### 主仓 Git 状态

收工前执行了 `git status --short`、`git diff --stat`、`git diff --name-only`、`git diff --cached --name-only`，均无输出。当前 HEAD 为 `358d5f0`，时间为 `2026-10-18T20:16:19+09:00`。随后本交接文件是本次收工唯一新建文件；不进行 Git 写操作。

今日已存在本地提交：

- `690b44c`：新增 ESP1 设计稿。
- `fe3e21b`：ESP1 动态配置实现、设计/计划/测试及文档。
- `740b82a`：发布计划、固件包说明与统一验证记录等。
- `358d5f0`：更新发布计划及三台最终验证记录。

这些是收工时观察到的既有提交，不声称由本收工步骤创建。`.DS_Store` 等系统文件不计作核心成果。

### 主仓核心文件清单

以下由今日 `git log --name-status`、当前文档与本次执行证据联合确认：

```text
docs/superpowers/specs/2026-10-18-esp1-runtime-temperature-settings-design.md
docs/superpowers/plans/2026-10-18-esp1-runtime-temperature-settings.md
docs/superpowers/plans/2026-10-18-three-esp-release-verification.md
docs/verification/2026-10-18-esp1-temp-config-package.md
docs/verification/2026-10-18-three-esp-release-verification.md
include/temp_config_secret.example.hpp
lib/temp_config/include/temp_config.hpp
lib/temp_config/include/temp_config_runtime.hpp
lib/temp_config/src/temp_config.cpp
lib/temp_config/src/temp_config_runtime.cpp
lib/temperature_engine/include/temperature_engine.hpp
lib/temperature_engine/src/temperature_engine.cpp
src/main.cpp
test/run_temperature_settings.sh
test/test_temp_config.cpp
test/test_temp_config_main.cpp
test/test_temp_config_runtime.cpp
test/test_temperature_settings_engine.cpp
test/test_lan_main_pass.cpp
test/temp_config_runtime_stubs/*
README.md
.gitignore
```

ESP1 实现四缸配置应用、阈值更新与主循环采样边界，保留活动告警状态；TCF1 使用 HMAC、启动挑战、版本、成功 Apply 去重与双槽持久化。真实密钥头被忽略，不属于公开源码或交接正文。

### 跨仓成果（来自本次已执行操作及统一记录，非收工时重新扫描）

- Web：`temperature-config.mjs`、`water-target.mjs`、`lan.mjs`、`page.mjs` 及 UI/API/测试，完成独立“设备设置”入口；保存笔记与应用设备分开，三台分别显示确认或部分失败。只发送服务器读取的已保存版本，不发送未保存草稿。
- 修复 WTC1 假成功：养水状态失效、过期或没有可信设备来源时拒绝提交；成功应答须匹配目标、轮次、挑战、版本，页面才能显示“已应用”。
- ESP2：TCF1 仅拥有逻辑缸6；Pleco 小阈值结构与候选计时更新；WTC1 当前轮目标、持久化与 Bark 通知队列实现。
- ESP3：TCF1 仅拥有逻辑缸5，沿用现有草缸告警与 PendingAlerts；不另建清理队列框架。
- 实机发现 ESP2 一次签名配置读取耗时 3400ms，超过 Web 原1200ms等待。新增3500ms实际UDP延迟回归先红后绿，仅将 Web 两个配置客户端等待改为8000ms；固件不因此重刷。
- 相邻仓当前提交/脏状态：**【未确认】**，继续工作前在对应拥有方复核；不要据主仓干净推断其他仓干净。ESP3 在本次实现阶段未初始化 Git，不自动初始化。

## 3. 已确认决策与职责边界

- TZ 明确授权补齐最小 Web TCF1 路径、生成并装载三台独立真实密钥、全量鱼缸系统软件验证，通过后逐台身份核对并刷写。三次设备接入由 TZ 分别确认。
- 真实配置密钥状态均为 **set**。各仓私有头为 `include/temp_config_secret.hpp`，互异随机32字节、0600、Git忽略；Web读取同一私有头，无第二份长期密钥副本。不得打印、上传、提交私有头或固件包。
- 三台配置应用无跨设备原子提交或自动回滚。超时只有限重发同一报文；存储结果未确认（结果3）关闭本启动后续写入，先读取对账，不自动盲重试。
- 手动养水目标仅作用于当前正在养水轮次，不带入下一轮。非“养水中”不得设置。ESP2负责 Bark 提示，Web不重复发通知。
- 继续保留 HeatControl、继电器、气泵及已有安全门；不为测试伪造活动养水状态、放宽动物安全规则或清空NVS。
- 对所有 Bark 类别先做本地规则/队列/消息与模拟发送覆盖；不把通过本地测试解释为手机实际收件。
- 8000ms为现场兼容修复，证据是3400ms实机延迟及TCF1/WTC1延迟回归，不是新增协议或控制策略。

## 4. 验证状态

### 软件执行与结果

这些测试在本次发布执行中已运行；收工步骤仅核对留存结果，不重新跑全套、不重启服务。

| 所属 | 已运行命令或程序 | 结果 |
|---|---|---|
| ESP1 | `sh test/run_temperature_settings.sh` | 协议、持久化、阈值、适配器及主循环边界通过 |
| ESP1 | `sh test/run_lan_receive.sh`、`sh test/run_water_query.sh` | 接收、掉线/恢复、查询与Tab5合约通过 |
| ESP1 | `python3 .build/release-20261018/run_native.py` | 13个原有程序通过；日志14条PASS包含程序内部额外PASS，不能误计为14个程序 |
| ESP1 | `node --test cloud/tencent-scf/test/*.test.mjs cloud/bark-forwarder/index.test.mjs` | 61/61 |
| ESP2 | `sh test/run_temperature_settings.sh`、`sh test/run_water_target_settings.sh` | 通过 |
| ESP2 | `sh test/run_safety_runtime.sh` | 21场景通过 |
| ESP2 | `python3 .build/release-20261018/run_native.py`、`sh test/run_basicr4_protocol.sh` | 8个程序通过；协议failures=0 |
| ESP2 | `sh test/run_bark_paths.sh` | 实际养水/气泵通知分支提取，本地替身发送验证通过 |
| ESP2/3 | 各仓 `test_bark_format.cpp` 编译运行 | 各18种格式组合通过 |
| ESP3 | `sh test/run_temperature_settings.sh all`、原草缸核心/诊断程序 | 通过 |
| Home Platform | `TAB5_PRIVATE_RELEASE_TEST=true node --test tab5-web/test/cpp-config-contract.test.mjs` | 真实私有密钥、三台实际C++控制器及WTC1本地联调1/1 |
| Web | `node --test tests/tab5*.test.mjs tests/agent-boundary-contract.test.mjs tests/web-service-startup-contract.test.mjs tests/platform-theme.test.mjs` | 发布回归40/40 |
| Home Platform | `node --test tab5-web/test/config-network-delay.test.mjs tab5-web/test/lan.test.mjs tab5-web/test/temperature-config.test.mjs tab5-web/test/water-target.test.mjs` | 等待修复后22/22 |
| Web | `node --test tests/tab5-device-settings.test.mjs tests/tab5-device-settings-browser.test.mjs tests/tab5-settings-browser.test.mjs tests/tab5-fishtanks.test.mjs` | 等待修复后6/6 |

修改JS语法及相关仓 `git diff --check` 通过。三台正式PlatformIO目标均构建成功，镜像与私有包摘要核对通过。没有运行无关Agent的完整测试。

Bark覆盖包括：ESP1四缸高低温N2/N3、升级/重复/恢复、故障、快速温变、主回水温差、日报、连接告警及云转发；ESP2异形缸、养水开始/重置/完成/故障/输出异常/目标变更和气泵时段/确认/抑制/锁存；ESP3草缸及pending覆盖。详细矩阵见统一验证记录。

### 实机与正式服务证据

| 节点 | 已刷写版本 | 实际达到的证据 |
|---|---|---|
| ESP1 | `esp1-temp-config-20261018.1` | 实时身份/分区、应用写入、独立verify_flash、40秒启动版本/KEY_SET/READY/Wi-Fi/采样/ESP2与ESP3接收 |
| ESP2 | `esp2-water-target-20261018.2` | 身份/分区、应用写入/读回、35秒诊断/ESP1报文/控制轮询、真实密钥TCF1验签；未捕获启动串口版本标记 |
| ESP3 | `esp3-temp-config-20261018.1` | 私有身份守卫通过、分区、应用写入/读回、35秒诊断/有效采样/3次UDP成功、真实密钥TCF1验签；未捕获启动串口版本标记 |

全部仅写应用0x10000，保留NVS、bootloader、分区表。ESP2/3版本由镜像读回摘要与打包版本确定，不伪称串口已读到版本。

正式Web已有 `com.tz.agent-web-service` 已重载，LaunchAgent持久配置以下四项为true：

```text
TAB5_TEMPERATURE_CONFIG_ENABLED
TAB5_TEMPERATURE_CONFIG_APPLY_ENABLED
TAB5_WATER_TARGET_ENABLED
TAB5_WATER_TARGET_APPLY_ENABLED
```

正式HTTP健康、页面、设备配置读取200，三角色available=true，六缸有有效当前值且当次均normal。实际客户端“读取设备现值→原样同值应用→再读取”三台通过，阈值和版本均不变（均版本0）。这不等于新阈值写入和物理掉电恢复已验收。

当次WTC1返回inactive、editable=false、not_active，符合非养水中禁止编辑。尚未在活动养水轮次修改目标。收工时没有再次查询在线状态，因此不声称上述即时状态持续至下次开工。

### 私有固件包与结果位置

三包均为各自拥有仓的 `.build/releases/espN-real-key-20261018.zip`，并有同名解压目录；0600文件、0700目录，含凭据，只能本地保存。旧unconfigured包为历史归档，不应重新刷入。

```text
/Users/tristanzh/agent/agent11-fishtank-monitor/.build/releases/esp1-real-key-20261018.zip
/Users/tristanzh/agent/agent11-fishtank-extension/.build/releases/esp2-real-key-20261018.zip
/Users/tristanzh/agent/agent11-fishtank-grass/.build/releases/esp3-real-key-20261018.zip
各ESP仓：.build/release-20261018/espN-flash-result.json
Home Platform：.build/release-20261018/formal-web-live-read.json
Home Platform：.build/release-20261018/three-device-live-same-value.json
Home Platform：.build/release-20261018/esp2-read-latency.json
Home Platform：.build/release-20261018/config-clients-final.log
Home Platform：.build/release-20261018/web-final-regression.log
Home Platform：.build/release-20261018/web-launchagent-before-fish-settings.plist
```

## 5. 未解决事项及现象

1. **现场验收未齐**：手机真实Bark收件、新阈值写入后的掉电持久化、活动养水轮次目标修改/通知、Tab5实屏、负载物理动作及长期运行未全部验证。不能以软件通过或同值应用替代。
2. **快捷指令曾一直等待**：TZ明确确认“SmartLight接入后就可以了”。现有快捷指令有云查询及灯板本地联动两个步骤；本次没有修改快捷指令或SmartLight。灯板离线时本地请求可能影响结果展示，但本次未逐动作采集完整iOS错误链，不能把这一推断写成完整根因闭环。若要改变超时/失败继续行为，应先确认最小方案。
3. **观察窗口有限**：没有现场panic不等于持续稳定；当前没有安排自动后台监听或跨对话通知。
4. **历史段落可能误读**：统一验证记录顶部“最终实机进度”是最终结果，下方“尚未刷写/尚未启用”是保留的阶段记录。不要照旧段落重复刷写。当前交接写明最终状态，收工不额外改写历史文档。

## 6. 下一步行动

没有待裁决的实现架构问题；下一阶段是由TZ安排现场验收，不默认重写或重刷固件。

- [ ] **Action-1：读交接与当前证据**。先读本文件，再看 `docs/verification/2026-10-18-three-esp-release-verification.md:3` 和 `docs/superpowers/plans/2026-10-18-three-esp-release-verification.md:31`；明确三台已刷写、正式Web已启用。
- [ ] **Action-2：确认今天要验收的现场项目**。若获准只读核验，在正式Web观察六缸当前值、设备设置读取和养水状态；非养水中仍应不可编辑。不要主动开启养水或切换负载。
- [ ] **Action-3：选择受控新值/持久化验收**。由TZ确认目标缸、合法阈值及恢复值，再测试设备确认、版本、重读和经允许的物理重启；保留数据，不擦NVS。
- [ ] **Action-4：活动轮次目标与Bark**。等待自然正在养水的轮次，先与TZ确认目标值和现场条件，再验证仅本轮生效、Bark实际手机收件及下一轮自动目标；不为测试伪造状态。
- [ ] **Action-5：安排必要运行观察**。根据实际现象选最小日志与窗口；没有新故障不重复全套、不扩大范围。

以上为接续建议，不是对实发通知、物理负载、掉电或额外Git写入的新授权。现有获批实现无需重复询问授权；新物理操作按具体范围核对。

## 7. 证据索引与本次收工范围

- 主仓 `AGENTS.md`：固件、云、刷写、实物、观察分层；安全与密钥边界。
- 统一验证：`docs/verification/2026-10-18-three-esp-release-verification.md`，顶部为最终实机结果。
- 发布计划：`docs/superpowers/plans/2026-10-18-three-esp-release-verification.md`，五步骤已勾选，剩余为现场验收。
- Git证据：收工前工作区/暂存区干净；今日历史使用 `git log --since='2026-10-18T00:00:00+09:00' --name-status --oneline`，最新HEAD `358d5f0`。
- ESP1日志：本仓 `.build/release-20261018/` 本次收工已只读复核；其余拥有仓结果引用本次执行与统一验证记录，未越界重新扫描。
- 用户确认：补齐最小TCF1路径后继续真实密钥测试和刷写；ESP1/ESP2/ESP3逐台接入；SmartLight接入后手机快捷查询恢复；“今天收工”。
- 本收工步骤只创建本文件，不改其他代码/历史交接/记忆、不运行功能测试、不重启服务、不操作硬件、不提交或推送Git。

TZ可人工修改本交接；下次启动以本地最终文本为准。
