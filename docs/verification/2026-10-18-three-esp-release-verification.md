# ESP1 / ESP2 / ESP3 真实密钥发布验证（2026-10-18）

## 最终实机进度：三台已刷写，正式Web联调通过

ESP1/ESP2/ESP3均已完成实时身份、分区及私有镜像摘要核对，仅写应用0x10000，write_flash与独立verify_flash通过，NVS、bootloader、分区表保留。ESP3镜像版本 `esp3-temp-config-20261018.1`；35秒运行观察收到诊断应答、有效探头采样和3次成功UDP发送，无发送失败或panic。启动日志未捕获，其版本由读回镜像摘要确认，配置密钥及接口由实际TCF1签名应答确认。

正式Web3000已有launchd服务已启用TCF1/WTC1读取与显式应用开关并重载。原LaunchAgent私有备份在Home Platform `.build/release-20261018/web-launchagent-before-fish-settings.plist`。未新建服务或改动其他环境配置。

实机联调发现ESP2一次签名读取应答耗时3400ms（随后706/32/49ms），超过原Web每次1200ms等待；现有同步设备查询可推迟配置tick。新增真实UDP延迟3500ms的TCF1/WTC1回归，旧实现两者均失败。仅将两个Web客户端响应等待增至8000ms，保留鉴权、同报文有限重试与存储异常关闭写入规则；固件未再改动。客户端含新回归22/22通过，Web受影响HTTP/浏览器回归6/6通过，语法及diff检查通过。初次现场同值应用三台均曾返回成功，但后续ESP2读取超时，未计作验收通过；等待修复后完整重跑通过。

正式HTTP /api/status、鱼缸页面、三台设备配置读取均200，所有角色available=true。六缸均normal且有当前值。进一步通过Web实际客户端读取三台现值、原样同值应用、再次读取，三台确认成功，阈值及配置版本均未变化（均版本0），没有改变用户阈值。只读WTC1状态显示inactive、editable=false、reason=not_active；当前不允许输入养水目标。未为验收人工启动养水或操作负载。

现场结果保留在各ESP仓 `.build/release-20261018/espN-flash-result.json` 以及Home Platform `.build/release-20261018/formal-web-live-read.json`、`three-device-live-same-value.json`、`esp2-read-latency.json`；均为脱敏本地文件。没有声称新值持久化掉电测试、WTC1活动轮次修改/实际Bark手机收件、继电器物理动作或长期运行全部验收。此前手机快捷指令等待问题由TZ确认SmartLight接入后恢复，不归因为ESP1固件故障。

以下“尚未刷写/尚未启用”属于先前阶段记录，以本节为准。软件与实机接口检查通过，不等于全部物理功能和长期验收完成。

## 最新进度：ESP2已刷写

ESP2实时MCU身份匹配，两个串口别名均空闲。私有包、当前构建和源码摘要一致；读取实际分区表与构建一致，应用分区空间足够。仅写应用地址0x10000，write_flash及独立verify_flash均通过，NVS、bootloader和分区表保留。镜像版本为 `esp2-water-target-20261018.2`。

35秒运行观察收到DIAG应答、ESP1报文及控制轮询，未观察到panic或存储异常标记。启动日志已过去，未捕获串口版本、KEY_SET、READY；不将这些标记计作验证通过。随后通过登记身份对应的唯一LAN邻居定位，使用Web实际客户端完成真实配置密钥TCF1只读请求与应答验签，确认角色2、逻辑缸6、配置版本0、source1。没有应用新阈值或养水目标，也未发送继电器/气泵测试命令。脱敏记录在ESP2仓 `.build/release-20261018/esp2-flash-result.json`。

当前ESP1/ESP2已刷写，ESP3待接入。下方原“ESP2尚未刷写”记录为先前阶段状态，由本节覆盖；正式Web启用、WTC1现场目标修改、手机Bark实际收件与长期验收仍开放。

## 当前结论与边界

TZ 已明确授权补齐 Web 最小 TCF1 路径、填入真实密钥、全量鱼缸系统软件验证，并在通过后刷写。当前软件验证和三个正式目标构建通过；三个私有应用固件包已保存。ESP1 已完成实时芯片身份匹配、串口占用核查和实时分区表核对，仅写入应用地址0x10000；`write_flash` 与独立 `verify_flash` 均通过，NVS、bootloader和分区表保留。40秒启动观察确认版本 `esp1-temp-config-20261018.1`、TEMP_CFG_KEY_SET、TEMP_CFG_READY、Wi-Fi连接、采样、ESP2/ESP3报文接收，未观察到panic。ESP2/ESP3尚未刷写。

最高证据：ESP1实机刷写/读回及40秒启动观察；真实配置密钥下，Web 编解码与三台实际 C++ 配置控制器本地进程联调、Web HTTP/浏览器回归、固件原生测试和正式目标构建。ESP2/ESP3尚未运行本次新固件；此证据不等于手机收到 Bark、真实继电器动作、Tab5 实屏、物理掉电或长期现场验收。正式 Web3000 未重载启用新配置开关；现有现场状态保持。没有向手机批量发送 Bark，没有操作实际加热器或气泵。

## 最小实现与审阅修复

Web 新增独立“设备设置”读取/应用入口。保存笔记仍只保存笔记；应用只使用服务器读取的已保存版本，不发送浏览器草稿。设备来源必须是已鉴权且未过期的遥测来源；TCF1 固定104字节、端口35116，按三角色固定缸号、HMAC、启动挑战和版本确认。仅超时有限重发同一报文；结果3或应用结果不确定时，本启动关闭该设备后续写入。三台分别报告成功/失败，无跨设备原子提交和自动回滚。

最终独立审阅发现旧 WTC1 路径在养水状态失效时可能返回200，页面误报成功；回归先复现后修复。POST 时非养水中、过期或无可信设备来源返回409；签名成功应答仍必须匹配目标、轮次、启动挑战和预期版本。Web 仅在设备明确确认后显示“已应用”。既有仅当前轮、下一轮恢复自动目标以及 ESP2 目标修改 Bark 队列语义保持。

三台配置密钥均为 set、互异随机32字节，仅保存于各仓忽略的私有头（0600）。Web 读取相同私有头，不另存密钥副本。密钥、真实签名报文和设备身份不写入报告。固件包包含私有凭据，目录0700、文件及压缩包0600，仅本机保存。

## 执行验证

以下命令均在所属仓执行，结果为通过。日志位于 ESP 各仓 `.build/release-20261018/` 与 Home Platform `.build/`。

| 所属仓 | 命令 / 范围 | 结果 |
|---|---|---|
| Home Platform | `node --test tab5-web/test/lan.test.mjs tab5-web/test/water-target.test.mjs tab5-web/test/temperature-config.test.mjs` | 21/21 |
| Home Platform | `TAB5_PRIVATE_RELEASE_TEST=true node --test tab5-web/test/cpp-config-contract.test.mjs` | 1/1，真实私有配置密钥、三台实际控制器、WTC1、丢ACK去重、同值不写、存储失败关闭写入 |
| Web | `node --test tests/tab5*.test.mjs tests/agent-boundary-contract.test.mjs tests/web-service-startup-contract.test.mjs tests/platform-theme.test.mjs` | 40/40，含 HTTP、浏览器、布局与平台边界 |
| ESP1 | `sh test/run_temperature_settings.sh` | 核心协议、真实运行适配、主循环更新边界通过 |
| ESP1 | `sh test/run_lan_receive.sh`、`sh test/run_water_query.sh` | UDP 有界处理、掉线/恢复、六缸查询与 Tab5 合约通过 |
| ESP1 | `python3 .build/release-20261018/run_native.py` | 13 个原有原生测试程序通过 |
| ESP1 | `node --test cloud/tencent-scf/test/*.test.mjs cloud/bark-forwarder/index.test.mjs` | 61/61 |
| ESP2 | `sh test/run_temperature_settings.sh`、`sh test/run_water_target_settings.sh` | TCF1、Pleco、WTC1、目标通知、主循环、安全边界通过 |
| ESP2 | `sh test/run_safety_runtime.sh` | 21 个故障/持久化/控制场景通过 |
| ESP2 | `python3 .build/release-20261018/run_native.py` | 8 个原有原生测试程序通过 |
| ESP2 | `sh test/run_basicr4_protocol.sh` | failures=0；公开固定cJSON下载校验，无设备操作 |
| ESP2 | `sh test/run_bark_paths.sh` | 提取实际 main.cpp 养水/气泵通知分支，本地发送替身验证通过 |
| ESP2 / ESP3 | `c++ -std=c++17 -Wall -Wextra -Werror -Iinclude test/test_bark_format.cpp src/{pleco,grass}_alert.cpp ...` | 各18种消息组合通过，分别使用各仓对应源文件 |
| ESP3 | `sh test/run_temperature_settings.sh all` | 核心、运行适配、主循环、pending/采样发布通过 |
| ESP3 | 原有 `test_grass_core.cpp` / `test_grass_diagnostics.cpp` 原生编译执行 | 两程序 exit0 |

修改的 JavaScript 模块 `node --check` 通过；Home Platform、Web 与 ESP Git 仓 `git diff --check` 通过。Web 回归初次从错误目录启动因相对 fixture 路径失败，已在拥有测试的 Web 仓重跑通过；不作为产品缺陷。未运行无关 Agent 产品测试。

## Bark 本地覆盖矩阵

| 路径 | 已执行覆盖 |
|---|---|
| ESP1 四缸及主/回水探头 | 高/低温N2/N3、升级/重复/恢复、探头故障、快速温变、主回水温差；temperature_engine / simulation / settings / transport_contract |
| ESP1 通知编排 | 告警限次、队列、失败重试、恢复覆盖历史、各缸作用域及消息格式；transport_contract / active_event_snapshot |
| ESP1 日报与连接 | 两个日报时点、探头统计；daily_summary。ESP2/3掉线/恢复及接收中Bark处理；lan_receive。云端心跳/离线/恢复与Bark转发；cloud61项 |
| ESP2 异形缸 | N2首次/恢复、N3限两次重复、探头异常/恢复、阈值切换保留活动状态；pleco_alert / settings；消息全类型×状态×级别18组合 |
| ESP2 养水 | 开始/重置文字，完成及未确认关闭，探头失效、无目标、开关未知、输出异常小时节流且最多3次，稳定OFF不提醒；water_preparation / safety_runtime / 实际report_water_decision分支 |
| ESP2 Web目标变更 | 本轮有效性、持久化确认、通知入队/成功/失败、重复请求不重复入队；water_target_settings / safety_runtime / 真实密钥C++联调 |
| ESP2 气泵 | 07:00与20:00边界、无时钟/无LAN抑制、12小时抑制状态、60秒故障确认、OFF及UNKNOWN/OFFLINE、发送失败重试、成功锁存及ON恢复；实际process_airpump_monitor分支 |
| ESP3 水草缸 | 高/低温、N2/N3、故障/恢复、重复限额、阈值切换和pending自然覆盖/延后投递；grass_core / grass_settings / main；消息18组合 |

所有上述通知均在本地捕获或模拟传输，没有实发。未证明 Bark 服务/TLS/手机展示或实际断网计时的现场结果；这些应在刷写后的受控现场验收记录，不通过人为制造加热/气泵危险状态验证。

## 固件和归档

| 节点 | 正式环境 | 固件版本 | Flash |
|---|---|---|---|
| ESP1 | waveshare_esp32s3_n16r8 | esp1-temp-config-20261018.1 | 1372967 / 6553600 |
| ESP2 | waveshare_esp32s3_n16r8_extension | esp2-water-target-20261018.2 | 1145315 / 6553600 |
| ESP3 | esp3_grass | esp3-temp-config-20261018.1 | 1134806 / 1310720 |

三个 `pio run -e <环境>` 均 SUCCESS。包分别在各仓 `.build/releases/espN-real-key-20261018.zip`；旧 unconfigured 包保留，仅作为历史版本。包内仅应用 firmware.bin、manifest.json、SHA256SUMS.txt、README.txt，不含私有头。已检查实际二进制存在本机配置密钥（仅输出set）、实际分区可容纳、ZIP完整性、文件逐字节一致和摘要。manifest 记录当前本地源码摘要及未提交工作区来源，不声称干净tag。仅允许核对身份后写0x10000；不擦NVS、不写bootloader/分区表。

## 尚未完成的现场阶段

1. ESP2/ESP3 USB接入并实时身份匹配、串口占用核查（ESP1已完成）。
2. ESP2/ESP3应用固件刷写、读回、启动版本及配置可用状态核验（ESP1已完成）。
3. 正式Web3000启用TCF1/WTC1读取/应用开关并重载；以设备实际应答验证读取、同值应用、逐台结果、持久化及当前轮目标。
4. 受控现场Bark收件、既有水温/Tab5/查询/养水/气泵功能验收和必要的运行观察。硬件功能未由本地软件测试替代。

## ESP1实机刷写记录

已从实时MCU查询确认登记ESP1，所用串口无其他进程占用。实际读取0x8000分区表与构建逐字节匹配，目标应用分区可容纳本包。使用明确 `--chip esp32s3 --port <已核对ESP1串口> --baud 460800 write_flash 0x10000 <私有包firmware.bin>`，随后独立 `verify_flash 0x10000 <同一镜像>` 均exit0。写入镜像SHA256与归档manifest一致。串口原始日志不保存、不输出设备身份/网络/凭据；仅保留 `.build/release-20261018/esp1-flash-result.json` 的脱敏结果。未触碰SmartLight，未改写任何其他设备。尚未完成正式Web TCF1应用、手机实际Bark收件和长期现场观察。
