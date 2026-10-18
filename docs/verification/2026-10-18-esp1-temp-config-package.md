# ESP1 动态阈值固件软件包

日期：2026-10-18。TZ 授权生成并保存刷写软件包，本次未进行设备刷写。

- 本地包：`.build/releases/2026-10-18-esp1-temp-config-unconfigured.tar.gz`（830,258 字节，权限 0600，Git 忽略）。
- 解包目录：`.build/releases/2026-10-18-esp1-temp-config-unconfigured/`（目录权限 0700）。
- 压缩包 SHA-256：`69b2d85ae521671e1acaae7a8478c2a74fb21cfbd54a268fae37612907d4c03f`。
- 内容：`firmware.bin`、`manifest.json`、`SHA256SUMS`、`README.md`。
- 固件：`esp1-temp-config-20261018.1`；目标：`waveshare_esp32s3_n16r8`。
- 应用镜像：1,373,376 字节；SHA-256：`1add64ded53e78c991fadf67a529d8bff9bd73b21ca477fb19345200d8402eaf`。
- 构建分区表解析：OTA `app0` 位于 `0x10000`，容量 `0x640000`，镜像可容纳。该信息来自构建产物，未读取或证明当前设备分区表。

复用本会话已通过的最终 ESP1 构建，打包前核对固件摘要及关键生产源码时间，打包后从压缩包读出固件重新计算摘要；解包目录执行 `shasum -a 256 -c SHA256SUMS`，三项均 OK。清单记录关键源码哈希和未提交工作树状态。未改变源码或构建输入，因此未重复执行已通过的测试/构建。

**配置密钥未设置，动态配置入口关闭。** 本包可以保留为应用镜像，但不能列为动态配置已启用的生产候选。启用须另行准备 ESP1/后端匹配的独立私有配置密钥并重建。包中可能含其他既有凭据，仅在本地私有保存，不上传、不提交 Git。

后续获得明确刷写授权后，须实时核对 ESP1 MCU 身份、串口占用和设备分区容量，仅写应用 `0x10000`，不擦除或覆盖 NVS、bootloader、分区表。软件测试/构建记录见[实施计划](../superpowers/plans/2026-10-18-esp1-runtime-temperature-settings.md)。本次未验证真实配置、物理断电恢复、Bark/Tab5 或长时运行。
