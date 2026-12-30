# 构建和第三方依赖

当前参考配置走 B 路线 overlay；旧上游播放器、旧源码首装 core 打包入口和相关补丁已经移除。当前运行时安装与组件清单见 [当前配置安装资料](CURRENT_INSTALL.md)，已有基线的更新步骤见 [AI 更新指南](../Agent_Install_Gudie.md)。

## 依赖

- Python 3.10+、Git、ADB；
- Linux ARM 交叉工具链（`/opt/zx300-toolchain`）；
- 目标 Rust 工具链与 `armv7-unknown-linux-gnueabihf` 目标；
- 当前设备的 Sony 运行时库和头文件，用于 bridge 构建；不由仓库分发；
- cJSON、curl、mbedTLS 的固定版本与下载哈希见 `tools/pan/dependencies.json`；
- QR Code generator 位于 `third_party/qrcodegen`，许可见其 `LICENSE.txt`；
- Rust-lite 策略源码位于 `tools/native-cloud/rust-lite`。

## 当前构建命令

```sh
export PATH="$HOME/.cargo/bin:/opt/zx300-toolchain/bin:$PATH"

# launcher + sony-cloud-body.js + sony-db-scan（默认 Rust-lite、no-wili）
ZX300_NO_WILIWILI=1 ZX300_RUST_LITE=1 ZX300_POLICY_TEST=0 sh tools/build_native_cloud.sh

# cloud-music
ZX300_RUST_LITE=1 sh tools/build_cloud_music.sh

# bridge 协议 helper（cloud-player）
# 需要 SONY_SYSROOT / SONY_LIBS 指向目标设备的 Sony C++ 运行时库
sh scripts/build_first_install_native.sh
```

`scripts/build_first_install_native.sh` 仍会构建 launcher 之外的 native 组件、bridge 协议 helper 和 `lms-player`；它不再依赖旧上游播放器源码。`tools/build_native_cloud.sh` 不再依赖旧上游源码目录，并同时生成 `lms-player` 与当前 QML。

## 源码布局

| 路径 | 内容 |
| --- | --- |
| `/opt/zx300-toolchain` | arm-linux-gnueabihf 编译器包装、glibc 2.23 兼容头/库、ALSA 1.0.19 静态库 |
| `tools/display/egl-headers` | 显示包装构建使用的 EGL/KHR 头文件 |
| `build/pan-r22` | cJSON、mbedTLS、curl 及交叉构建产物 |
| `third_party/qrcodegen` | QR Code generator C 源码与 MIT 许可 |
| `tools/native-cloud` | launcher 服务、bridge 协议、Rust-lite、播放控制 |
| `tools/player-bridge` | 库存 PlayerService bridge 与协议 helper |
| `resources/sony-cloud` | 当前 Sony 注入 QML、网易云界面与 WebDAV 页面 |

## Rust-lite 与电源

`tools/build_native_cloud.sh` 和 `scripts/build_first_install_native.sh` 默认启用 [Rust 内存压力检测、缓存调度和 BPM 计算](../tools/native-cloud/rust-lite/README.md)。设置 `ZX300_RUST_LITE=0` 可显式构建 C 对照版。启用时需要 Rust 的 `armv7-unknown-linux-gnueabihf` 目标及 GNU readelf。当前参考机 launcher 使用 Rust-lite；C-only 只作为对照/诊断。

启用 Rust-lite 时在内存紧张情况下暂停后台复制，优先保留当前播放。Rust 的内存调度和 BPM 运算可独立运行。Hagoromo 的 Sony 2.02 内核曾在释放 zram 页时崩溃，仓库不包含 zram/swap 启用代码；不要在设备上启用 zram/swap。

## 构建产物与验证

- `build/sony-cloud-r31/launcher`
- `build/sony-cloud-r31/sony-cloud-body.js`
- `build/pan-r22/cloud-music`
- `network/cloud-player`（由 bridge helper 构建）
- `tools/native-cloud/WALKMAN_PLAYER_NOTES.md` 记录 bridge/helper 到库存 `PlayerService` 的调用方式。

当前参考配置不依赖旧上游播放器、旧补丁或旧首装 core；旧版本 core 附件仅作为历史发布资料。设备侧的安装、文件哈希和回退检查以 [CURRENT_INSTALL.md](CURRENT_INSTALL.md) 与 `installer/remix.py` 为准。
