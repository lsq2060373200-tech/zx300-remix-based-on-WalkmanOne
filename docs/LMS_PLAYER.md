# LMS SlimProto 播放端

LMS（Lyrion Music Server）服务端仍运行在 PC、NAS 或树莓派上；ZX300A 只运行一个原生 SlimProto 接收端，不运行 LMS 服务端、数据库、转码器、Squeezelite 或 Debian chroot。

## 音频路径

```text
LMS :3483 ── SlimProto ──> lms-player
                               ├─ 写 /contents/.zx300a/lms/stream-*.flac|mp3
                               ├─ 本地 HTTP 127.0.0.1:<随机端口>
                               └─ TAKEOVER URL ──> libzx300_player_bridge.so
                                                     └─ 库存 PlayerService/SoundService
```

`lms-player` 只做编码流接收、落盘、浏览器 HTTP 和 bridge 命令；不接收 PCM，不解码，不拥有 PlayerService。bridge 仍在 `HgrmMediaPlayerApp` 内。

## 入口与状态页

- `resources/sony-cloud/SonyLmsEntry.qml` 定位原生 SensMe 图标，把入口放在其下方（文件共享入口左侧）；找不到 SensMe 标签时退到文件夹下方一格的左侧。
- 点击入口只打开连接/播放器状态页，不提供曲库浏览。曲库选择、队列和下一首使用手机 xTune 或 LMS Web 控制 `ZX300A-LMS`。
- 进入页面时通过现有的 `zxdav` 本地 WiFi 控制接口请求连接已保存网络；离开时请求断开。开机不会自动连接 WiFi。
- 状态页读取 `/tmp/lms-player.status`，显示 adapter 状态、播放器名和服务器。

## 构建与安装

`tools/build_native_cloud.sh` 会生成：

- `build/sony-cloud-r31/lms-player`（来自 `tools/lms-player/lms_player.cpp`）
- `build/sony-cloud-r31/sony-cloud-body.js`（包含 `SonyLmsEntry.qml`）

安装位置：

- `/system/vendor/rockbox-zx300/network/lms-player`
- `/system/vendor/rockbox-zx300/sony-cloud-body.js`
- `/system/vendor/rockbox-zx300/sony-cloud-entry.sh`（启动 adapter）

`sony-cloud-entry.sh` 在 QML 注入时启动 `lms-player`；`sony-cloud-entry.sh` 本身在开机/QML 注入路径运行。adapter 只监听 LMS 的地址/端口，不主动请求 WiFi。页面关闭后 WiFi 断开，adapter 继续等待下一次连接。

当前参考哈希见 [当前配置安装资料](CURRENT_INSTALL.md)。adapter 的源码编译参数和构建方式见 `tools/build_native_cloud.sh`；`scripts/build_first_install_native.sh` 也构建同一二进制。

## 当前验证

- LMS 9.0.3 中注册为 `ZX300A-LMS`，playerid 为 `02:08:22:94:c9:fc`。
- 通过 LMS 队列加载 FLAC 曲目 `31776` 后，`lms-player` 下载编码流并交给 bridge；bridge 状态 `cloud=1`，播放进度正常推进。
- `pause 1` / `pause 0` 映射到 bridge 的 `PAUSE`；`stop` 后 bridge 恢复库存队列。
- 两首队列实测：首曲 Seek 到尾部后自动进入第二首，LMS `playlist_cur_index` 从 0 变为 1，bridge 当前曲目总时长切换到第二首的 246.493 秒。
- 开机无 WiFi 自动连接；页面请求 WiFi 后 adapter 可注册；最终关闭 WiFi 后离开页面。
- QML 注入通过 `js ok`；入口逻辑不在本页做本机曲库浏览。

## 已知限制

- 第一版只支持 LMS 的 FLAC/MP3 编码流；DSD、转码和完整 DSP 配置没有扩展到 LMS。
- LMS 当前对本地文件的 SlimProto HTTP 响应未提供可用 `Content-Length`，adapter 会等整首编码流结束再 `TAKEOVER`；30 MB FLAC 实测启动延迟约 5–6 秒。这是后续可优化的重点。
- 尚未实现 LMS 队列的向前/向后 Seek；bridge 端可以 Seek，但 adapter 还没有把 SlimProto 的 skip-ahead 映射进去。
- 状态页不是曲库浏览页；如果需要 xTune 式本机浏览，页面/封面内存需要单独预算。
- 页面 WiFi 控制复用了 `zxdav` 的本地接口；如果禁用 `zxdav`/文件共享服务，页面不会自动联网，需要先恢复该服务。
