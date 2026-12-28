# Cinder 再分发与许可声明

本页记录当前首装包内的 Cinder Wi-Fi 组件的许可、通知和源码提供方式。它是工程记录，不构成法律意见；发布前应按许可证原文复核。

当前发布：<https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/tag/v0.4.0-current.20261228>（预发布，非商业分发）。发布附件包含 `Cinder-LICENSES.zip`、`Cinder-v0.4.6-rc3-source.tar.gz`、`MANIFEST.txt`、`SHA256SUMS`，首装包内也带有同一套许可文本。

## 结论

按 Cinder `v0.4.6-rc3` 自带的 [LICENSE](../LICENSES/Cinder-LICENSE.txt)（PolyForm Noncommercial License 1.0.0）：

- **可以**为非商业目的使用、修改、分享和再分发；
- **不可以**出售 Cinder，或把它并入出售的产品；
- 再分发时必须让接收者拿到许可证文本或链接，以及所有 `Required Notice:` 行；
- Cinder 的 Wi-Fi 目录和内核模块包含 GPL-2.0 组件，也包含 BSD/ISC/LGPL 等第三方组件，需要同时携带对应的第三方通知和许可证文本；
- 本项目发布的包保持免费、非商业；不把 Cinder 重许可为 MIT 或其他许可证。

本项目的当前 GitHub release 使用免费非商业分发方式，随包附带许可文本、第三方通知和源码提供说明。

## 当前 release 的声明材料

包内 `system/vendor/rockbox-zx300/licenses/` 已包含：

- `Cinder-LICENSE.txt`：PolyForm Noncommercial 1.0.0，含 Required Notice；
- `Cinder-VERSION.txt`：Cinder 版本 `v0.4.6-rc3` 和源码位置；
- `Cinder-WiFi-GPL-2.0.txt`：Cinder Wi-Fi 目录的 GPL-2.0 文本；
- `Cinder-WiFi-NOTICE.txt`：Wi-Fi 组件和第三方项目清单；
- `Cinder-WiFi-*.txt`：wifi/licenses 下的第三方许可证文本；
- `Cinder-SOURCE-OFFER.txt`：GPL/LGPL 对应源码和构建脚本位置、源码提供说明。

仓库的 [LICENSES](../LICENSES) 目录保存同一份许可证文本，便于直接查阅。

## 源码与构建

- Cinder 源码：<https://github.com/superwilso/Cinder/tree/v0.4.6-rc3>
- Cinder 版本：`v0.4.6-rc3`，提交 `a11a554`
- Wi-Fi 构建：Cinder 的 `wifi/README.md`、`wifi/build.sh`、`wifi/build-userland.sh`
- 内核模块来自 Sony NW-A50 系列的 GPL 内核源码树，加上 Cinder Wi-Fi 目录中的补丁；具体版本和补丁见 Cinder Wi-Fi 文档。
- `wpa_supplicant`（BSD-3-Clause）、`iw`（ISC）、`libnl`/`libnl-tiny`（LGPL-2.1）等第三方源码版本和校验值由 Cinder 构建脚本固定。

`Cinder-SOURCE-OFFER.txt` 提供至少三年的对应源码获取说明；如上游 URL 已包含对应源码，可通过该 URL 获取。

## 发布时的边界

- 不把 Cinder 或包含 Cinder 的包用于销售、付费分发或商业产品；
- 不在没有许可证文本、第三方通知和源码提供说明的情况下上传包；
- 不把 Cinder 文件重新标记为仓库主许可证；
- 修改 Cinder 文件时，保留 Required Notice 和原许可证文本，并遵循其变更条款。

## 参考

- [Cinder LICENSE](../LICENSES/Cinder-LICENSE.txt)
- [Cinder v0.4.6-rc3](https://github.com/superwilso/Cinder/tree/v0.4.6-rc3)
- [Cinder Wi-Fi NOTICE](../LICENSES/Cinder-WiFi-NOTICE.txt)
- [Cinder SOURCE OFFER](../LICENSES/Cinder-SOURCE-OFFER.txt)
- [PolyForm Noncommercial 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0)
