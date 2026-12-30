# LMS SlimProto 播放端

LMS（Lyrion Music Server）服务端仍运行在 PC、NAS 或树莓派上；ZX300A 只运行一个原生 SlimProto 控制端 `lms-player`，不运行 LMS 服务端、数据库、转码器、Squeezelite 或 Debian chroot。

## 音频路径

```text
LMS :3483 ── SlimProto 控制 ──> lms-player
                                  │  JSON-RPC status（取当前曲目 id/扩展名）
                                  └─ TAKEOVER http://lms:9000/music/<id>/download format=<ext>
                                       └─ libzx300_player_bridge.so
                                            └─ 库存 PlayerService/SoundService 直接读 LMS
```

`lms-player` 只做 SlimProto 控制、曲目 URL 查询和 bridge 命令；不接收/不落盘音频、不做解码、不提供本地 HTTP 代理、不拥有 PlayerService。bridge 仍在 `HgrmMediaPlayerApp` 内，复用库存 `PlayerService`/`SoundService`。

`/music/<id>/download` 是 LMS 自带的曲目读取 URL（带 `Content-Length`，返回原始文件），不是设备端下载/保存功能。使用它的原因是库存 PlayerService 对 LMS `/stream.mp3`（close-delimited、无 `Content-Length`）在流结束时会提前约 5.4 秒停住，且不会触发下一首；带长度的曲目 URL 可以完整播完、自动下一首并支持播放器内 Seek。

## 入口与状态页

- `resources/sony-cloud/SonyLmsEntry.qml` 定位原生 SensMe 图标，把入口放在其下方（文件共享入口左侧）；找不到 SensMe 标签时退到文件夹下方一格的左侧。
- 点击入口只打开连接/播放器状态页，不提供曲库浏览。曲库选择、队列和下一首使用手机 xTune 或 LMS Web 控制 `ZX300A-LMS`。
- 进入页面时通过现有的 `zxdav` 本地 WiFi 控制接口请求连接已保存网络；离开时请求断开。开机不会自动连接 WiFi。
- 状态页读取 `/tmp/lms-player.status`，显示 adapter 状态、播放器名和服务器。

## 格式与能力

HELO 能力按顺序 `dsf,dff,wav,alc,flc,mp3`（顺序决定 LMS 选哪个转换 profile）：

- `flc` 必须排在 `aif` 之前。LMS 有 `flc->aif` 规则；若广告 `aif`，所有 FLAC 曲目都会被转成 AIFF。因此 HELO 不广告 `aif`；AIFF 原文件通过本曲目的 `/music/<id>/download`（hint `aiff`）原生播放。
- 原文件扩展名在 `flac/mp3/m4a/dsf/dff/wav/aif/aiff/ape` 时，走带长度的曲目 URL 原生播放（已实测：FLAC、MP3、ALAC/M4A、DSF、DFF、WAV、AIFF、APE）。
- 其他格式（Ogg/Opus/AAC/WMA/WavPack/MPC 等）或拿不到曲目 id 时，回退到 LMS `/stream.mp3?player=...`；此时取决于 LMS 转码（当前能力下通常转 FLAC/MP3），没有 `Content-Length`，末尾可能少约 5.4 秒，且靠 bridge 进度/停滞判断收尾。
- 曲目 URL 查询来自 `POST /jsonrpc.js` 的 `status - 1 tags:u`：需要先发 STMs 让 LMS 把 `playlist_cur_index` 推进到新曲目；adapter 在 STMs 后等待 120ms 再查询，避免自动下一首时取到上一首的 id。

## 控制流程

1. 收到 `strm-s`：映射 strm 格式字节到扩展名，保存 `/stream.mp3?player=...` 作为回退 URL。
2. 发 `STMc`、`STMs`（提前标记开始，供 LMS 推进索引），等待 120ms，查询当前曲目 `id` 与 URL 扩展名。
3. 异步 `TAKEOVER http://<lms-host>:9000/music/<id>/download format=<ext>`；bridge 返回 `OK` 后进入播放状态。若主 URL 失败且扩展名/格式可回退，则 `TAKEOVER` 回退到 `/stream.mp3`（hint 用 strm 格式扩展名）。
4. 暂停/恢复/停止：`strm-p` → bridge `PAUSE 1` + `STMp`；`strm-u` → `PAUSE 0` + `STMr`；`strm-q/f` → `RESTORE` + `STMf`。
5. 曲尾：bridge `cur >= total - 500`，或 `cur` 停滞 ≥2.5s 且接近总长（用于无长度回退流/编码器延迟）时向 LMS 发 `STMd`；LMS 自动推进队列，adapter 再处理下一首。`strm-a`（skip-ahead）目前忽略。
6. 每条曲目一个 generation；TAKEOVER 结果带 generation 记录，旧流/旧响应不会串到新曲目。

## 构建与安装

`tools/build_native_cloud.sh` 会生成：

- `build/sony-cloud-r31/lms-player`（来自 `tools/lms-player/lms_player.cpp`）
- `build/sony-cloud-r31/sony-cloud-body.js`（包含 `SonyLmsEntry.qml`）

安装位置：

- `/system/vendor/rockbox-zx300/network/lms-player`（253,768 字节，SHA-256 `feae80deb75e8a8ad54970cfbb5e5a196a3fa30a5e426e5d19e5de916dec0588`）
- `/system/vendor/rockbox-zx300/libzx300_player_bridge.so`（313,864 字节，SHA-256 `db159b031f8847ff47d96f7b21bc1f44f545019e579bab7be6c47f482a97906e`；`TAKEOVER <url> format=<ext>`）
- `/system/vendor/rockbox-zx300/sony-cloud-body.js`（未变，`eeb2339ab4e1aa379153e3ca6b3c4ce3563130d567ee3427f09fc1b065439c5e`）
- `/system/vendor/rockbox-zx300/sony-cloud-entry.sh`（未变，`94f5ae3fe4c8dd55b7d6b5de8f8bd1fd31b6504c146cff35d728b6d17d9c6e52`）

`sony-cloud-entry.sh` 在 QML 注入时启动 `lms-player`；adapter 只连接 LMS 地址/端口，不主动请求 WiFi。页面关闭后 WiFi 断开，adapter 继续等待下一次连接。

## 已验证（2026-12-31，LMS 9.0.3，设备 104537A5018758）

真实曲目在库存 PlayerService 上播放，bridge `cloud=1`、`cur` 持续前进：

- FLAC `22324`：`/music/22324/download`，总长 30.120s；播到末尾后自动切到队列中的 MP3 `23852`。
- MP3 `23852`：总长 238.527s；Seek 到 80s 后播到尾并自动切下一首（FLAC `22324`）。
- DSF `25956`：format `dsf`，总长 265.346s。
- DFF `25259`：format `dff`，总长 236.046s。
- WAV `27522`：format `wav`，总长 100.740s。
- ALAC/M4A `26648`：format `m4a`，总长 329.259s。
- AIFF `27662`：format `aiff`（原始 AIFF，经 LMS 曲目 URL 直接读出，不经 LMS 转码），总长 259.899s。
- APE `28554`：format `ape`，总长 216.360s。
- 暂停/恢复：bridge `paused` 1↔0，进度冻结/继续。
- `/system` 只读；开机无 WiFi 自动连接。

## 已知限制

- `strm-a`（LMS 队列 Seek）未映射；播放器内部的 bridge Seek 在带长度 URL 下可用（已用 bridge-ctl Seek 验证曲尾自动切歌）。
- 重连 LMS 时若 LMS 处于播放态，LMS 可能从断点续播；当前 adapter 会用整首曲目 URL 从头播放，LMS 显示的时间由本设备上报，不会延续续播偏移。
- bridge 的 Unix socket 只在库存 app 调用过 `SetTrackSequence` 后出现；设备重启后如果还没有任何库存播放动作，LMS 自动续播的第一次 `TAKEOVER` 可能失败（此时需先让库存队列播放/恢复一次，或在 LMS 里重新点一首歌）。
- 只有上述白名单原始扩展名走带长度的曲目 URL；其他格式回退到 LMS `/stream.mp3`（无 `Content-Length`，末尾约 5.4 秒可能丢失，自动下一首靠停滞/时长补偿）。
- 状态页不是曲库浏览页；曲库选择、队列和下一首仍用手机 xTune 或 LMS Web。
- 页面 WiFi 控制复用 `zxdav` 的本地接口；如果禁用 `zxdav`/文件共享服务，页面不会自动联网，需要先恢复该服务。
