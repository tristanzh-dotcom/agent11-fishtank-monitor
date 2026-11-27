# ESP-SH1 身份登记与首次刷写

2026-11-13，TZ 确认新连接设备为 ESP-SH1，授权刷写固件，并将设备身份记录到长期记忆和 Obsidian。

## 身份证据

- 连接时仅有一个 USB 串口目标，位于当时的 `/dev/cu.usbmodem2101`。
- `esptool read_mac` 成功，确认 ESP32-C3。`esptool flash_id` 成功，确认 4 MB flash。
- 实际 MCU 身份与工作区及已有私有硬件登记中的身份不同，已绑定为 ESP-SH1。
- 原始身份保存在 `/Users/tristanzh/.config/agent-hardware/esp-sh1-identity.json`，权限 0600。
- 工作区硬件登记表记录私有文件位置。`/Users/tristanzh/.config/agent-hardware/esp_sh1_check.py` 自动定位已登记 USB 设备并核对实时 MCU，成功返回 `ESP_SH1_IDENTITY_MATCH` 和当前端口。

后续可直接复用设备归属与私有映射。USB 端口随连接变化，刷写时由脚本自动定位和核对。

## 刷写与校验

执行目录为 `/Users/tristanzh/agent/agent11-fishtank-shanghai`。本次写入前自动核对成功，使用以下目标和显式端口。

```sh
/Users/tristanzh/.platformio/penv/bin/pio run -e esp_sh1 -t upload --upload-port /dev/cu.usbmodem2101
```

退出码为 0，结果为 SUCCESS。bootloader、分区、boot_app0、应用 4 个写入段均返回 `Hash of data verified`。应用 SHA-256 与软件检查阶段一致。

```text
27e953f9a1e62e607c9ea0b85314805c6cc2b42794f4dfb79babf4ccb884f1a2
```

随后执行独立的应用回读比较。

```sh
/Users/tristanzh/.platformio/penv/bin/python /Users/tristanzh/.platformio/packages/tool-esptoolpy/esptool.py --chip esp32c3 --port /dev/cu.usbmodem2101 --after hard_reset verify_flash 0x10000 .pio/build/esp_sh1/firmware.bin
```

退出码为 0，比较了 1,121,968 bytes。串口在保持监听时按 esptool 的原生 USB 硬复位序列重启，观察到以下输出。

```text
rst:0x15 (USB_UART_CHIP_RESET),boot:0xe (SPI_FAST_FLASH_BOOT)
ESP-SH1 software-ready; private configuration required
```

脱敏执行日志位于新固件工程的 `.build/flash.log`、`.build/verify-flash.log`、`.build/boot.log`。最高证据阶段已达到物理刷写、回读比较和应用启动观察。

## 持久记录与配置状态

本次身份映射已记录到工作区硬件表、本地私有身份文件、长期记忆扩展笔记和 AgentAssetVault 的 `02_Hardware/20_Units/agent11`。长期记忆和 Obsidian 保存私有身份文件引用与使用方式。

本次沿用此前完成软件检查的空配置镜像。私有配置状态为 placeholder，Wi-Fi、探头 ROM、BASICR4 凭据、上海 Bark 和云端参数及证书待配置。GPIO4 分配来自 TZ 确认，实际传感器读取仍待配置后观察。

真实温度、加热棒关断与复位、云端发布、家人手机 Bark 收件和“上海查询”仍待验收。
