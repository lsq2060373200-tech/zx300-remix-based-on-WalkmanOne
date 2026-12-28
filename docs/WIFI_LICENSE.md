# WiFi 组件与许可声明

当前首装包包含 bridge、launcher、cloud-music、QML、WebDAV 等 Remix 组件，也包含 WiFi 组件。本页只说明 WiFi 组件的许可；其他组件不因这一节改变许可。

WiFi 组件版本为 `v0.4.6-rc3`，按 GPL-2.0 及第三方许可证分发：

- WiFi 内核模块、配置脚本和启动辅助脚本使用 GPL-2.0；
- 内核模块对应的 Sony GPL 内核源码和上游组件源码义务继续适用；
- `wpa_supplicant` 使用 BSD-3-Clause，`iw` 使用 ISC，`libnl`/`libnl-tiny` 使用 LGPL-2.1，OpenSSL 使用 Apache-2.0，其余组件按其自身许可证处理。

本包不包含 WiFi 组件上游主程序的应用代码、其 PolyForm 许可或 Required Notice；如果以后加入该上游主程序，需要重新按对应许可处理。

## 包内材料

core 和 full 包的 `system/vendor/rockbox-zx300/licenses/` 包含：

- WiFi 组件的 GPL-2.0 文本；
- WiFi 第三方通知和第三方许可证文本；
- WiFi 版本、构建来源和 GPL/LGPL 源码提供说明。

当前包不另发独立的许可证包或源码归档；GPL/LGPL 对应源码和构建脚本位置写在包内源码提供说明中。

## 当前发布

<https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/tag/v0.4.0-current.20261228>

本页是工程记录，不构成法律意见；公开发布前仍建议让熟悉 GPL 合规的人复核。
