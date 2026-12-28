# Cinder WiFi 组件与许可声明

当前首装包只包含 Cinder 的 `wifi/` 组件（版本 `v0.4.6-rc3`），不包含 Cinder 主程序 `cinder-home` 或其他 Cinder 应用代码。许可按 Cinder 仓库自己的分层说明处理：

- Cinder 主程序和 `cinder-home` 等 Cinder 自有代码使用 PolyForm Noncommercial 1.0.0；本项目没有把这类代码放进 WiFi-only 包。
- Cinder 的 `wifi/` 目录、构建脚本、补丁和设备脚本使用 **GPL-2.0**。Cinder 的 `wifi/README.md` 明确写明 "Everything here is GPL-2.0 ... kept apart from Cinder's own files for that reason."
- 随包的 `wpa_supplicant`、`iw`、Linux backports/MediaTek 驱动等还分别受 BSD-3-Clause、ISC、GPL-2.0、LGPL-2.1、Apache-2.0 等上游许可证约束。

本页是工程记录，不构成法律意见；公开发布前仍建议让熟悉 GPL 合规的人复核。

当前预发布：<https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/tag/v0.4.0-current.20261228>

## Cinder WiFi 的构建来源

| 文件 | 来源 | 主要许可 |
| --- | --- | --- |
| `compat.ko`、`cfg80211.ko` | Sony GPL 内核树中的 Linux backports 3.17.1 | GPL-2.0 |
| `mtk_wmt_wifi_soc.ko` | Sony GPL 内核树中的 MediaTek CONSYS WMT glue | GPL-2.0 |
| `wlan_mt.ko` | Sony GPL 内核树中的 MediaTek `mt_soc` WLAN 驱动，Cinder 加了两处补丁 | GPL-2.0 |
| `wpa_supplicant`、`wpa_cli` | wpa_supplicant 2.12，静态构建 OpenSSL 3.5.9，链接 libnl-tiny | BSD-3-Clause、OpenSSL Apache-2.0、libnl-tiny LGPL-2.1 |
| `iw` | iw 5.19，静态构建 libnl 3.7.0 | ISC、libnl LGPL-2.1 |
| `dhcp.sh` | Cinder 的 `wifi/device/dhcp.sh` | GPL-2.0 |
| `start-wifi.sh`、`wifictl.sh` | 本项目自己的 ZX300 Remix 脚本，运行时调用上面的 Cinder WiFi 文件 | 本项目许可证 |

## 当前包内的许可材料

包内 `system/vendor/rockbox-zx300/licenses/` 包含：

- `Cinder-VERSION.txt`：Cinder WiFi 版本和来源；
- `Cinder-WiFi-GPL-2.0.txt`：`wifi/` 组件的 GPL-2.0 文本；
- `Cinder-WiFi-NOTICE.txt`：Wi-Fi 组件和第三方项目清单；
- `Cinder-WiFi-*.txt`：wpa_supplicant、iw、OpenSSL、LGPL、curl 等第三方许可证文本；
- `Cinder-SOURCE-OFFER.txt`：GPL/LGPL 对应源码和构建脚本位置、源码提供说明。

Cinder 主程序的 PolyForm Noncommercial 许可证、Required Notice 和 `cinder-home` 源码不放入本 WiFi-only 包。Cinder WiFi 源码不另发附件，其 `wifi/` 目录、构建脚本、补丁和许可文件可以从 Cinder 上游 v0.4.6-rc3 获取；源码位置也写在 `Cinder-SOURCE-OFFER.txt`。

## 源码与构建

- Cinder WiFi 源码：<https://github.com/superwilso/Cinder/tree/v0.4.6-rc3/wifi>
- Cinder 版本：`v0.4.6-rc3`，提交 `a11a554`
- 构建脚本：`wifi/README.md`、`wifi/build.sh`、`wifi/build-userland.sh`
- 内核模块来自 Sony NW-A50 系列的 GPL 内核源码树，加 Cinder `wifi/patches/` 中的补丁。
- `wpa_supplicant`、`iw`、`libnl`/`libnl-tiny` 等上游版本和校验值由 Cinder 构建脚本固定。

`Cinder-SOURCE-OFFER.txt` 提供至少三年的对应源码获取说明；如果上游 URL 已经包含对应源码，可通过该 URL 获取。

## 边界

- WiFi-only 包不等于 Cinder 主程序包；不要把它描述为包含 Cinder 应用；
- 如果以后把 `cinder-home` 或其他 Cinder 主程序代码加入发布包，需要重新按 PolyForm Noncommercial 1.0.0 处理并附带其 Required Notice；
- `wifi/` 的 GPL-2.0 义务、第三方许可证义务和源码提供义务不能省略；
- 不把 Cinder WiFi 文件重新标记为本项目主许可证。

## 参考

- [Cinder v0.4.6-rc3](https://github.com/superwilso/Cinder/tree/v0.4.6-rc3)
- [Cinder WiFi README](https://github.com/superwilso/Cinder/blob/v0.4.6-rc3/wifi/README.md)
- [Cinder WiFi LICENSE](https://github.com/superwilso/Cinder/blob/v0.4.6-rc3/wifi/LICENSE)
- [Cinder WiFi NOTICE](https://github.com/superwilso/Cinder/blob/v0.4.6-rc3/wifi/NOTICE)
- [Cinder SOURCE OFFER](../LICENSES/Cinder-SOURCE-OFFER.txt)
