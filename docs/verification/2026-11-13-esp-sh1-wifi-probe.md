# ESP-SH1 北京 Wi-Fi 与温度探头检查

日期为 2026-11-13。TZ 授权将 ESP1 当前 SSID 和密码用于 ESP-SH1 的北京调试，并将唯一温度探头命名为“上海南美大缸”。

## Wi-Fi 配置与实机证据

- 从 ESP1 的本地私有 `include/secrets.hpp` 精确复制 Wi-Fi 两项配置，写入 ESP-SH1 的本地私有头文件，权限为 0600。逐项比较相等，配置状态为 set。
- ESP-SH1 的独立 BASICR4、Bark、心跳认证与证书字段继续为 unset。
- 以登记的实时 MCU 身份核对目标，写入应用地址 `0x10000`。`write_flash` 与独立 `verify_flash` 均退出 0。
- 首次带 Wi-Fi 的监控入口观察到 `wifi=set probe=unset control=unset`。随后连续两次采样诊断确认当前连接 SSID 与配置相等，记录为 `wifi=connected`。接线复测后的最终结果见末节。

## 初次探头检查

使用与正式固件相同的 GPIO4、OneWire 和 DallasTemperature 依赖，在临时检查镜像中枚举总线。最初 6 次扫描和后续 9 次观察均检测到 0 个设备。

补充的 3 次总线检查显示 GPIO4 空闲电平为高，presence 为 0。该次没有取得探头 ROM 或温度读数，单独这份证据无法确定具体故障部件。随后 TZ 按接线说明重新连接。

探头监控名称已配置为“上海南美大缸”，告警标题、摘要和采样诊断复用同一名称。该次 ROM 状态为 unset，接线复测后完成固定绑定。

临时检查后恢复正式监控固件，启动与实际采样输出为以下内容。

```text
ESP-SH1 software-ready; wifi=set probe=unset control=unset
SAMPLE name=上海南美大缸 valid=0 temperature_c=nan wifi=pending
SAMPLE name=上海南美大缸 valid=0 temperature_c=nan wifi=connected
SAMPLE name=上海南美大缸 valid=0 temperature_c=nan wifi=connected
```

## 定向软件检查

更新现有 runtime 测试中的用户指定名称，先观察到旧告警标题导致断言失败，再将显示名称集中到现有配置常量。相同定向测试修正后 PASS。

```sh
c++ -std=c++17 -Wall -Wextra -Werror -Iinclude -I../agent11-fishtank-monitor/lib/heartbeat_contract/include -I../agent11-fishtank-monitor/lib/active_event_snapshot/include -I../agent11-fishtank-monitor/lib/temperature_engine/include test/test_runtime.cpp src/runtime.cpp src/grass_alert.cpp src/pending_alert.cpp ../agent11-fishtank-monitor/lib/heartbeat_contract/src/heartbeat_contract.cpp -o .build/runtime-test
.build/runtime-test
PLATFORMIO_SETTING_ENABLE_TELEMETRY=no /Users/tristanzh/.platformio/penv/bin/pio run -e esp_sh1
```

当时唯一目标构建成功，RAM 为 40,116 / 327,680 bytes，Flash 为 1,090,900 / 1,310,720 bytes。绑定前的应用镜像为 1,122,976 bytes，SHA-256 如下。

```text
49e422a146acd7e68c62aa5db84940b89fd59f7a7e9e5c398b24c7527b08480a
```

脱敏日志位于新固件工程 `.build/commissioning-samples.log`、`.build/commissioning-bus.log`、`.build/wifi-probe-flash.log`、`.build/wifi-probe-verify.log` 和 `.build/wifi-probe-boot.log`。

## 接线复测

TZ 已按三线供电图重新接线并重新连接 USB。接线说明采用 VDD 接 3V3、GND 接 GND、DATA 接 GPIO4，并在 DATA 与 3V3 间使用 4.7kΩ 上拉。[DS18B20 官方资料](https://www.analog.com/media/en/technical-documentation/data-sheets/ds18b20.pdf.)、[官方上拉说明](https://support.analog.com/en-US/knowledgebase/article/000094969)

复测连续枚举到 1 个 OneWire 设备、1 支有效 DS18B20，GPIO4 空闲为高，presence 为 1。连续 3 次新转换读数均为 21.4375°C，Wi-Fi 已连接。ROM 一致，独立主机 CRC 校验通过。

已将该唯一 ROM 写入本地私有 `include/secrets.hpp`，固定绑定为“上海南美大缸”。原始 ROM 同步保存到私有设备映射和私有探头检查记录，文件权限均为 0600。

## 最终固件与实际读取

只重建直接受私有配置影响的 `esp_sh1` 目标，退出 0、SUCCESS。RAM 为 40,116 / 327,680 bytes，Flash 为 1,091,700 / 1,310,720 bytes，应用镜像为 1,124,080 bytes。

```text
58f0e6cc6aeab9824f643e047be81f2c5fefd2a9ff356004e388a0ed66fa7015
```

实时 MCU 自动匹配通过后，以显式端口对 `0x10000` 写入该镜像，随后独立 `verify_flash`。两次命令均退出 0，应用回读比较成功。监控固件启动后取得以下连续采样。

```text
ESP-SH1 software-ready; wifi=set probe=set control=unset
SAMPLE name=上海南美大缸 valid=1 temperature_c=21.4375 wifi=pending
SAMPLE name=上海南美大缸 valid=1 temperature_c=21.4375 wifi=connected
SAMPLE name=上海南美大缸 valid=1 temperature_c=21.4375 wifi=connected
SAMPLE name=上海南美大缸 valid=1 temperature_c=21.4375 wifi=connected
```

接线检查的串口采集按完整换行组装，兼容 12 位转换约 750ms 期间分段抵达的数据，字段解析包括 DS18B20 名称中的数字。原始探头 ROM 仅进入私有配置与检查记录，日志保存脱敏结果。

最终证据位于新固件工程 `.build/probe-recheck-samples.log`、`.build/probe-bound-flash.log`、`.build/probe-bound-verify.log`、`.build/probe-bound-boot.log` 和 `.build/probe-bound-result.json`。

当前最高证据阶段为带实际北京 Wi-Fi 和固定探头配置的固件刷写、应用回读比较、实际联网及连续有效温度读取。BASICR4、Bark 与云端仍待配置和现场验收。
