# ESP1 审计修复固件刷写记录

日期：2026-10-19（Asia/Tokyo）。TZ 明确授权“已接入ESP1，开始固件刷写”，重新插拔后继续原授权。本次只操作 ESP1。

## 镜像与前置核验

- 当前源码 HEAD：`1592c176ce7671d2a6ab108de236e93023cc953a`，刷写前工作区干净；相对上次固件的功能差异为未知配置读取错误下的锁写修复及回归测试。
- 重新执行 `/Users/tristanzh/.platformio/penv/bin/pio run -e waveshare_esp32s3_n16r8`，SUCCESS。
- 实时 `read-mac` 与工作区硬件注册表的 ESP1 不可变身份匹配；两个串口别名均未被其他进程占用。没有输出或保存原始 MCU 身份、网络和串口原文。
- 实际读取 `0x8000` 分区表，与构建产物逐字节匹配；`app0` 位于 `0x10000`，容量 `6553600` 字节。
- 私有固件冻结至 `.build/release-20261019-esp1-audit/firmware.bin`，大小 `1373376` 字节，小于应用容量。配置密钥状态为 set，已仅以布尔方式确认镜像包含当前配置密钥。
- SHA-256：`c5eb8fc236e9e7ab393a149a4d8d48a1cec7357ab8c37e271d4fb9f751698a36`，与本次审计修复候选一致。manifest 记录源码摘要，文件位于权限受限的本地目录。

## 执行结果

1. 使用已核验 ESP1 的明确串口、`--chip esp32s3 --baud 460800`，仅执行 `write-flash 0x10000 <冻结应用镜像>`，exit 0，写入内建校验通过。
2. 随后单独执行 `verify-flash 0x10000 <同一镜像>`，exit 0。
3. 在 UART 观察器打开后复位，观察 35 秒：固件启动版本标记、`TEMP_CFG_KEY_SET`、`TEMP_CFG_READY`、Wi-Fi 连接标记均已捕获，收到 1 条采样日志；窗口内未发现 panic、watchdog 或 brownout 标记。

NVS、bootloader、分区表均未改写。没有发送新阈值、养水目标或通知测试，没有修改 ESP2／ESP3 固件或重载 Web。镜像摘要区分本次构建；既有启动版本字符串不作为唯一镜像依据。

## 证据位置和限制

脱敏结果在 `.build/release-20261019-esp1-audit/flash-result.json`，冻结镜像与 manifest 同目录。串口原文不落盘。固件构建、写入、独立读回和 35 秒启动观察已完成；此记录不证明新阈值的物理断电持久化、异常存储现场恢复、实际通知收件、其他接收端显示或长期运行。
