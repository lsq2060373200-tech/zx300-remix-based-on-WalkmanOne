# 用 AI 更新当前 ZX300 Remix 配置（NW-ZX300A / Walkman One 01.10）

> **从原厂 Sony 2.02 开始？** 先看 [从原厂 2.02 开始安装](docs/INSTALL_FROM_2.02.md)：核对原厂 2.02，下载 Wampy；想用 Walkman One 时先装 Walkman One 再装 Wampy；取得 ADB 后再进入源码首装。本页只负责已有 B 路线基线的 overlay 更新。

**这是 `lsq2060373200-tech/zx300-remix` 的当前配置 fork，不是上游官方发行版。** 本指南用于**已有当前 B 路线基线的设备**做 overlay 更新：Remix 自有 init、库存 `libqeglfs.so` + Remix 探针、Wampy-free 运行时、`PlayerService` bridge、VPT-free。原厂机、仍由 Wampy/旧 qeglfs 启动的设备、其他机型/固件或状态不明的设备必须停下；完整源码首装流程见 [源码首装](docs/FIRST_INSTALL.md)，当前配置的组件/构建说明见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。

> **需要源码首装时**：Windows/源码安装器原先固定使用的上游 `v0.4.0` core 附件已失效。当前 fork 的 [0.4.0 核心包补档](docs/CORE_PACKAGE_0.4.0.md) 提供可校验的 `zx300-remix-core-0.4.0.zip` 和 `prepare` 参数；按 [源码首装](docs/FIRST_INSTALL.md) 使用。本页的 overlay 步骤仍不适用于原厂/Wampy 首装。

## 参考设备与范围

- 设备：NW-ZX300A，Walkman One 01.10（`/proc/cmdline` 中模型 ID `0x21000008`），root ADB。
- 基线：当前 B 路线 Remix，至少有 `/init.remix.rc`、库存 `libqeglfs.so`、`/system/vendor/rockbox-zx300` 基础文件、`libremix_qml_probe.so` 和 Remix 启动脚本。bridge 库/包装器可以尚不存在，本指南会安装它们。
- WiFi 模块属于单独的设备组件，见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。
- C PCM 播放器、`cloud-player.pcm` 与 R25.7 本地 DSEE 源码已移除；当前播放主路径只有 bridge。
- 只适用于本指南列出的文件与可选安装器固定清单；不修改 boot 镜像、`/init.rc`、`libqeglfs.so`、WiFi 模块或 Sony 私有库。需要切换 Wampy-free boot、qeglfs 或清掉 Wampy payload 时，应改走源码首装 + `finalize`。

## 复制给 AI

> 请从 `https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne` 的 `main` 获取当前配置源码，先完整阅读 `AGENTS.md`、本文件和 [当前配置安装资料](docs/CURRENT_INSTALL.md)。先克隆到新的干净目录，运行 `python3 -B scripts/check_install_source.py`，记录完整提交号；不要使用旧 Release、旧 tag 或缓存。
>
> 先只读核对：设备必须是 NW-ZX300A、Walkman One 01.10（模型 ID `0x21000008`）、root ADB；启动必须已是 Remix init（`/init.rc` import `init.remix.rc`，无 `/init.wampy.rc`），且 `libqeglfs.so` 为库存库。存在未完成的安装/更新事务或基线不符就停下并报告；不要刷 Wampy、不要调用 `first_install.py prepare/install/finalize`、不要清空旧事务。
>
> 按本指南第 4、5 节构建并安装**完整 overlay 表**：launcher、cloud-music、sony-cloud-body.js、sony-db-scan、bridge 库、bridge 协议 helper（`network/cloud-player`）、LMS SlimProto adapter（`network/lms-player`）、zxdav（含 wifi-watch/zxwifi-save/key）、wifictl.sh、sony-cloud-entry.sh、sony-handoff.sh、remix-boot.sh、remix-usb-sd.sh 及探针；不要只装 launcher/cloud-music/QML。bridge 只能链接目标设备自己的 Sony 库。C PCM 播放器已移除；不要安装旧 `cloud-player.pcm`。
>
> 当前参考配置还包含主界面电量百分比和有声读物与逐曲续播两个 Sony app 可选补丁。overlay 写完后先运行 `python3 tools/install_optional_features.py --check --serial <serial>`；未全部就绪时，在取得用户授权后运行 `--apply`（默认同时装电量和有声读物；用户只拒绝电量可加 `--no-battery`）。脚本会从目标设备读取并备份 app 三副本、libInitialObject、四个 capability、全部 en_US/zh_CN qm 与续播库，再只写回变化的文件；不要直接刷上游 2.02 UPG。若用户明确拒绝可选 Sony app 补丁，才跳过并在报告中标明未安装。
>
> 写入前备份所有将被替换的文件并记录 SHA-256，取得我的明确授权。只按本指南表格、上述可选安装脚本的固定清单和 `AGENTS.md` 更新文件；`HgrmMediaPlayerApp.appcfg` 只把 `command` 改为指向 `hgrm-bridge-launch.sh`，不得破坏原文件其他字段。写入后正常重启并验证 Wampy-free 启动、探针/bridge、开机动画自然停止、PlayerService/音效路径和 WiFi（如已安装）。禁止把账号、Cookie、配对密钥、个人音乐、设备备份、`wpa.conf` 或日志复制到仓库。
>
> 最后报告源码提交号、各文件 SHA-256、备份位置、完整 overlay 与可选补丁的安装/验收结果、仍未验证的项目。需要实体操作、缺少工具链/设备库或遇到不兼容时再联系我。

## 当前配置的主要功能

- 网易云音乐：直接源（Source Direct）、歌曲/专辑搜索、DSD 扫描与本地 DSD 标签；专辑艺术家、年份、曲目总数、光盘总数写入 MP3/FLAC；双语 LRC 与实时翻译；下载音频内嵌封面；缓存/下载进度、预取开关、暂停冻结；批量缓存复用已验证流；界面操作串行排队；实时列表 240px 缩略封面；播放页底部四个按钮（歌词、封面浏览、音效、播放队列）居中排列；播放模式（顺序/循环/随机）在下一首右侧切换；主页、搜索等非播放页使用当前封面的 8×8 小图，底部导航透明并叠加浅色蒙层，和主界面一起随封面变色；本地与实时流媒体播放页用主封面的 8×8 GPU 纹理取样，并用 ShaderEffect 做底部渐隐/渐变遮罩；切歌等待新封面时临时保留一张 240/360px 旧封面兜底，不额外加载背景封面；顶栏半透明磨砂悬浮栏显示输出、WiFi、缓存和电池，点击展开灰色磨砂音量面板；退出网易云自动断开 WiFi，息屏且未播放一分钟后断开 WiFi；进入网易云或息屏断开后亮屏恢复时自动连接已保存 WiFi；离开列表页会取消未完成加载；休眠后网关不通会自动复位 WiFi 芯片并重连；播放期间 probe 向 Sony 补报 cloud 状态，禁用 AutoSleep；本地下载与播放队列显示封面（内存紧张时以 64px 受限加载）；列表分页改为上一页/可修改页码/下一页；歌曲/专辑搜索结果支持分页；搜索列表封面使用 56px 缩略图；每日推荐、我的歌单、收藏专辑及歌单详情每页 10 条，其余列表仍为 20 条；歌单封面使用独立封面缓存键；播放队列显示封面；列表分页键上移到播放栏上方；翻页后列表回到顶部；在线列表封面等待缩略图版本确认后再显示，且不会被媒体缩略图任务长期阻塞；在线播放页封面 240–360px；本地音乐播放封面使用 720px 上限；本地专辑列表与本地歌曲列表封面分别限制在 64px/96px；封面与底部背景的渐变加长并更柔和；搜索词为空时点击搜索会复位到未搜索状态；电池百分比每 10 秒读取电池 sysfs，首次取样后做不对称平滑，并在界面重新显示时立即刷新；每次开机清理网易云封面（`*.jpg`）、歌词（`*.lrc`）、数字歌曲元数据（`[0-9]*.json`）、遗留 `stream-*` 临时播放文件和中断写入留下的孤儿临时图（`*.tmp.*`/`*.tmp`），但排除 `cloud/offline` 下的离线索引；保留 `wave-listening.json`、账号和下载音乐；本地下载索引缺少封面时从已下载 FLAC 内嵌封面自动生成缩略图。Sony 蓝牙输出可与 WiFi 同时在线播放。
- 私人漫游：主页“收藏与发现”与播放页更多菜单均可开启/退出；滚动队列最多 8 首，只保留播放页和歌词页，其余播放工具图标保留但置灰禁用，播放模式键禁用；退出时停止播放并恢复进入前的普通队列和位置，不自动续播。
- 文件 WebDAV：索尼主页第二页下方“文件共享”入口（文件夹图标正下方最后格）；默认关闭，页面控制 WiFi 和共享；WebDAV 根目录为并列的 `INTERNAL/`（本机存储）与 `SDCARD/`（SD 卡）；页面内 WiFi 选择器可扫描附近网络并输入密码连接，不打开网易云；默认关闭共享，关闭页面会停止共享并断开 WiFi。设备备份、固件、CFW 等目录不显示。源码与部署见 [文件 WebDAV](docs/WEBDAV.md)。
- 播放/音效：`HgrmMediaPlayerApp` 内的 `libzx300_player_bridge.so` 接管库存 PlayerService，网易云音频由 Sony 引擎/音效链处理；音效页的 DSEE HX Custom、Dynamic Normalizer、EQ10Band、DC Phase、Vinyl 编辑库存 `EffectCtrlDmp`；当前参考配置为 VPT-free；旧 R25.7 本地 DSEE/PCM helper 已移除。
- 网络：QML 支持 WiFi 扫描、连接、忘记网络；蓝牙 PAN 已移除。WiFi 需要单独的 WiFi 模块/用户态部署。
- 在线曲库刷新：`sony-db-scan` 在不重启 Sony 服务框架的情况下触发 MediaStoreService 扫描。
- 其他上游功能（每日推荐、离线缓存等）仍在本 fork 源码中。

## AI 调用顺序

### 1. 获取源码并固定提交

准备 Python 3.10+、Git、ADB、Linux ARM 交叉工具链、目标 Rust 工具链和当前设备的 Sony 运行时库/头文件；详见 [构建与依赖](docs/BUILD.md)。overlay 不需要重新生成 boot 镜像。

```sh
git clone --branch main --single-branch --no-tags https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne.git zx300-remix-source
cd zx300-remix-source
python3 -B scripts/check_install_source.py
```

成功后保存完整 `source_commit`。无法核对远程、HEAD 不一致或工作区不干净时，不要改用历史包。

### 2. 只读核对设备

```sh
adb shell id -u
# 应为 0（root ADB）

adb shell 'cat /proc/cmdline'
# 应含 icx_pm_helper.icx_modelid=0x21000008

adb shell 'grep -n "import init.remix.rc" /init.rc; test -f /init.remix.rc && echo REMIX_INIT; test ! -e /init.wampy.rc && echo NO_WAMPY_INIT'
adb shell 'test -f /system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg && cat /system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg'
adb shell '/system/xbin/busybox sha256sum /system/vendor/sony/plugins/platforms/libqeglfs.so'
# 应为 3940ef4396467148d5f10f9ae6ae083e1d77d3d66c568ef9bb52cb94878a08f7

adb shell 'ls -l /system/vendor/rockbox-zx300/launcher /system/vendor/rockbox-zx300/network/cloud-music /system/vendor/rockbox-zx300/sony-cloud-body.js /system/vendor/rockbox-zx300/libremix_qml_probe.so'
adb shell 'ls -la /data/zx300-remix-first 2>/dev/null'
```

- 机型/模型不符、启动仍由 Wampy 服务或 Wampy qeglfs 接管、或缺少 Remix init/probe 基线：停止，不要套用 overlay。
- `/data/zx300-remix-first` 存在但缺少 `complete`，或看到 WALKMAN 更新/安装画面：保持供电，按 [更新停滞时的只读检查](docs/UPDATE_STALLED.md) 处理后停止。
- 写入前停止播放并确认空闲；`/init.wampy.rc` 不应存在，`wampy`/`pstserver` 不应运行。
- WiFi 模块和 `start-wifi.sh` 属于单独的设备部署；不要在本 overlay 中覆盖 `/data/wifi-zx300` 或 `wpa.conf`。开机仅以 `prepare` 模式加载模块，不自动关联；网易云进入或文件共享页请求时由 `wifictl.sh` 连接。

### 3. 备份与授权

把将被替换的文件备份到目标电脑的新目录（不要放进仓库），记录每个文件的 SHA-256：

```text
/system/vendor/rockbox-zx300/launcher
/system/vendor/rockbox-zx300/sony-cloud-body.js
/system/vendor/rockbox-zx300/network/cloud-music
/system/vendor/rockbox-zx300/network/sony-db-scan
/system/vendor/rockbox-zx300/network/cloud-player
/system/vendor/rockbox-zx300/network/wifictl.sh
/system/vendor/rockbox-zx300/network/remix-usb-sd.sh
/system/vendor/rockbox-zx300/libzx300_player_bridge.so
/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh
/system/vendor/rockbox-zx300/libremix_qml_probe.so
/system/vendor/rockbox-zx300/remix-boot.sh
/system/vendor/rockbox-zx300/sony-cloud-entry.sh
/system/vendor/rockbox-zx300/sony-handoff.sh
/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg
```

缺少的旧文件也要记录；C PCM 播放器与 R25.7 本地 DSEE 回退已移除，不需要备份、构建或安装。写入前取得用户明确授权；只用目标设备自己的 Sony 库/头文件，禁止使用其他设备或未知来源的库。

可选补丁安装器会在写入前自动备份 app 三副本、libInitialObject、四个 capability、全部 en_US/zh_CN qm、libScreenshotShared/Origin、续播库以及当前 QML/启动脚本，并在备份目录写 `manifest.json`；如改为手工操作，也必须按 [有声读物与逐曲续播](docs/AUDIOBOOKS.md) 和 [库存状态栏电量补丁](docs/STOCK_BATTERY.md) 的清单备份。

### 4. 构建

以仓库根目录为工作区，使用新的输出目录。先构建基础部件：

```sh
export SRC="$PWD"
export OUT="$PWD/../zx300-current-build"
export SONY_SYSROOT=/path/to/device-sysroot
export SONY_LIBS=/path/to/device-sony-libs

ZX300_RUST_LITE=1 NATIVE_CLOUD_OUT="$OUT" sh tools/build_native_cloud.sh
sh tools/build_cloud_music.sh
cp build/pan-r22/cloud-music "$OUT/cloud-music"
sh tools/webdav/build.sh
cp tools/webdav/zxdav "$OUT/zxdav"
```

Windows/MSYS 若宿主机 `policy-test` 因系统 `link.exe` 冲突失败，可显式加 `ZX300_POLICY_TEST=0`；ARM 静态库、launcher 与 ABI/glibc 检查仍会执行。Linux 构建默认保留 host policy test。

bridge 库和协议 helper 需要目标设备的 Sony 库、头文件和 ARM C++ 工具链；构建命令及依赖见 [NetEase → Walkman PlayerService 集成说明](tools/native-cloud/WALKMAN_PLAYER_NOTES.md)。关键产物是：

- `libzx300_player_bridge.so`：来自 `tools/player-bridge/zx300_player_bridge.cpp`，在 `HgrmMediaPlayerApp` 内加载；当前 313,864 字节、SHA-256 `db159b03...`；`TAKEOVER <url> format=<ext>` 支持通用扩展名。蓝牙音量通过运行时 dlopen BtTransmitterService 走 AVRCP 步进，避免在预加载阶段把 Sony 库列为 NEEDED。
- `cloud-player`：来自 `tools/player-bridge/bridge_player.cpp`，安装为 `network/cloud-player`，是 bridge 协议 helper（479,384 字节，SHA-256 `07e54009...`；读取 ALSA 输出设备，有线写 ALSA master、蓝牙转发 AVRCP 步进；无 C PCM 回退）。
- `lms-player`：来自 `tools/lms-player/lms_player.cpp`，安装为 `network/lms-player`（253,768 字节，SHA-256 `feae80de...`）；作为 `ZX300A-LMS` 接入 LMS SlimProto，将 LMS 带 Content-Length 的 `/music/<id>/download` 曲目 URL 直接交给现有 bridge/库存 PlayerService，不落盘、不做本地 HTTP 代理、不做解码或曲库浏览；由 `sony-cloud-entry.sh` 启动。
- 探针使用仓库资产 `resources/remix-qml-probe/libremix_qml_probe.so`（当前 SHA-256 `77f124...`），不要现场加载旧未 strip 构建。
- 当前参考 launcher 使用 Rust-lite 构建（SHA-256 `1b4be9ea...`，2,547,588 字节；本地下载索引行携带专辑名，并在构建时生成专辑分组根目录与分组曲目目录，供 QML 按页懒加载；批量下载支持手动暂停/继续和覆盖自动暂停，私人漫游支持滚动小队列续播）；它通告 `queueRevision/queueCount`，500ms 状态轮询走 `pulse/...` 快路径，队列未变化时不再重复下发，并在新曲目确认播放后清理不再使用的旧 `stream-*`（保留当前、预取和正在保存的流）；`artPressure` 阈值与 C-only 对齐（停用 22/32MB、降级 36/46MB，RSS 不再提前触发），列表缩略图下载也不再受 Rust 内存忙/缩略图延迟门限影响。`sony-cloud-body.js` 由当前 QML 生成（472,489 字节，SHA-256 `eeb2339a...`；含搜索页关闭清理、按读音词频排序的拼音候选、专辑级列表封面、`f<专辑ID>` 480px 播放封面和同专辑切歌免重载、底栏已有 `a<专辑ID>` 时用 a 否则用 f 兜底、专辑页“下载专辑”、展开音量栏的批量下载进度条、未下载数量与暂停/继续按钮、本地下载同专辑多曲目按专辑归档且分组目录懒加载，归档外单曲保留工具按钮/多选、主页与根页面不显示左上退出键、设置页仅保留“返回 Sony”、进入网易云时底栏重置到音乐页、归档行异步识别期间不闪现单曲删除按钮、主页/播放页私人漫游滚动队列（播放页+歌词页、图标禁用、退出停止并恢复原队列））；`cloud-music`（Rust-lite）为 1,206,148 字节、SHA-256 `c46d106e...`（支持 `f` 完整专辑封面键；播放页红心收藏改用 `/api/song/like`）。构建命令中的 `ZX300_RUST_LITE=1` 不要改成 C-only；C-only 仅保留为对照/诊断构建。WebDAV `zxdav` 为 135,768 字节、SHA-256 `70615b70...`；`zxwifi-save` 为 33,896 字节、SHA-256 `27a9c7a57...`；`wifi-watch.sh` 为 4,749 字节、SHA-256 `cb67a66b9...`；`sony-cloud-entry.sh` 为 3,161 字节、SHA-256 `94f5ae3fe...`；`remix-boot.sh` 为 3,486 字节、SHA-256 `63be845c...`；`start-wifi.sh` 为 3,429 字节、SHA-256 `6c19ba20...`；`remix-usb-sd.sh` 为 1,948 字节、SHA-256 `36108e99...`。
- `cloud-player.pcm`、C PCM 播放器与本地 DSEE `r20-worker` 源码已移除；不要重新构建它们。

### 5. 安装当前 overlay

将所有替换按“临时文件 + 校验 + rename”写入，保持权限；下表是当前参考配置的完整 overlay：

| 源 / 产物 | 设备目标 |
| --- | --- |
| `$OUT/launcher` | `/system/vendor/rockbox-zx300/launcher` |
| `$OUT/sony-cloud-body.js` | `/system/vendor/rockbox-zx300/sony-cloud-body.js` |
| `$OUT/cloud-music` | `/system/vendor/rockbox-zx300/network/cloud-music` |
| `$OUT/sony-db-scan` | `/system/vendor/rockbox-zx300/network/sony-db-scan` |
| `$OUT/cloud-player`（bridge helper） | `/system/vendor/rockbox-zx300/network/cloud-player` |
| `$OUT/lms-player`（SlimProto adapter） | `/system/vendor/rockbox-zx300/network/lms-player` |
| `$OUT/libzx300_player_bridge.so` | `/system/vendor/rockbox-zx300/libzx300_player_bridge.so` |
| `tools/hgrm_bridge_launch_remix_probe.sh` | `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh` |
| `resources/remix-qml-probe/libremix_qml_probe.so` | `/system/vendor/rockbox-zx300/libremix_qml_probe.so` |
| `tools/remix_boot.sh` | `/system/vendor/rockbox-zx300/remix-boot.sh` |
| `tools/remix_usb_sd.sh` | `/system/vendor/rockbox-zx300/network/remix-usb-sd.sh` |
| `tools/zx300_sony_cloud_entry.sh` | `/system/vendor/rockbox-zx300/sony-cloud-entry.sh` |
| `tools/zx300_sony_handoff.sh` | `/system/vendor/rockbox-zx300/sony-handoff.sh` |
| `tools/pan/wifictl.sh` | `/system/vendor/rockbox-zx300/network/wifictl.sh` |
| `$OUT/zxdav` | `/data/zx-dav2/zxdav`（0700） |
| `tools/webdav/wifi-watch.sh` | `/data/zx-dav2/wifi-watch.sh`（0700） |
| `tools/webdav/wifi-save.c` 生成的 `zxwifi-save` | `/data/zx-dav2/zxwifi-save`（0700；运行时复制到 `/tmp/zx-dav2`） |
| 目标机生成的 34 字节 key | `/data/zx-dav2/key`（0644，不提交） |

- 可执行文件使用 `0755`，共享库/JS/配置使用 `0644`；属主按原文件。WebDAV 的 `/data/zx-dav2` 目录用 `0755`，`zxdav` 用 `0700`，key 用 `0644`（QML 以 uid 100 读取）；`/data` 为 noexec，启动脚本会复制到 `/tmp/zx-dav2` 运行。key 格式为 `/`+32 位小写十六进制+`/`。
- 最后将 `/system/vendor/sony/bin/HgrmMediaPlayerApp.appcfg` 的 `command` 行从当前值改为
  `command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`；保留 `name`、`type`、`hidden` 等字段，并保留备份。
- 不替换 `/system/vendor/sony/plugins/platforms/libqeglfs.so`、`/init.rc` 或 boot 镜像。缺少 Wampy-free init/stock qeglfs/probe 基线时，本表格不适用；先走 [源码首装](docs/FIRST_INSTALL.md)。
- 若设备还没有 bridge 所需的 Sony 私有库或设备库不匹配，停止并报告；不要从其他设备借用。
- 近期网易云功能（直接源、歌曲/专辑搜索、DSD 扫描、本地 DSD 标签、本地音乐在线歌词）由同一次构建的 `sony-cloud-body.js`、`cloud-music`、`launcher` 和 bridge/配套代码提供；按本节成组覆盖即可，没有单独的安装器。本地歌词依赖同一批 QML、launcher 和 `cloud-music`，只替换其中一件时会缺少 `lyricPending` 状态或本地歌词任务。播放模式切换（顺序/循环/随机）同样要求同一次构建的 `sony-cloud-body.js` 与 `launcher` 配套安装；顶栏半透明磨砂悬浮栏与音量面板、底部四图标布局、实时流媒体封面/背景（本地与实时流媒体用同一封面 GPU 纹理取色）在 QML 中，进入自动连接、退出与息屏空闲自动断网、休眠后 WiFi 数据路径自愈逻辑在 `launcher` 和 `wifictl.sh` 中，页面加载取消在 QML 中，播放时 probe 补报状态，需要分别使用同一次构建的文件。文件 WebDAV 还依赖 `sony-cloud-entry.sh` 中的启动块与 `/data/zx-dav2`。开机清理网易云封面/歌词/数字元数据/孤儿临时图缓存以及遗留 `stream-*` 临时播放文件（保留 `cloud/offline` 离线索引）由 `remix-boot.sh` 完成，需要和当前安装脚本一起更新。 切歌确认播放后由 launcher 回收当前/预取/缓存保存之外的旧 `stream-*`，异常中断遗留的流也不会跨曲目积累。

### 附加：当前参考配置的 Sony 补丁（AI 默认）

当前参考机的两个 Sony app 补丁由仓库内 [install_optional_features.py](tools/install_optional_features.py) 统一安装。它从目标机读取 Sony 文件（仓库不包含 Sony app/qm/origin），先备份到主机目录，再只写回变化的文件；默认同时包含主界面电量百分比与有声读物/逐曲续播。写入前仍须取得用户授权，重启后用 `--check` 验收。

```sh
python3 tools/install_optional_features.py --check --serial <serial>
python3 tools/install_optional_features.py --apply --serial <serial>
# 重启后
python3 tools/install_optional_features.py --check --serial <serial>
```

- 支持参考库存 app 的 f515 与 40863 两个 Walkman One 3.02 变体，以及已打电量/有声读物的已知中间状态；遇到未知 app 会停止，不会猜测偏移。
- `--no-battery` 只跳过电量补丁；`--no-resume` 只启用有声读物而不装逐曲续播库。默认两者都装。
- 安装器使用 `resources/audiobook-resume` 的 GPL-3.0 loader/module（源码在 `third_party/zx300-audiobooks`），并从目标机自己的 `libScreenshotShared.so` 派生 `libScreenshotOrigin.so`；不随仓库分发 Sony 文件。
- 安装器会检查当前 `sony-cloud-body.js` 是否含有声读物入口及 `QML_XHR_ALLOW_FILE_READ=1`。缺少时先按第 4、5 节更新当前 overlay；不能只装 app 补丁后声称当前参考配置完整。
- 失败时保留主机备份目录；按备份恢复，不要反复重刷。
- 主 app 与 `/system/etc/.mod/HgrmMediaPlayerApp_n` 必须存在；仅作为备份副本的 `HgrmMediaPlayerApp_vendor` 若缺失会打印 `SKIPPED_OPTIONAL` 并跳过，不会因此阻止功能安装。

### 附加：主界面电量百分比（当前参考配置，AI 默认）

当前参考机已安装；该补丁不打包进 core 或上面的 overlay 表，而由上面的可选安装器写入（不使用 Patchman）：

- 源文件与步骤见 [库存状态栏电量补丁](docs/STOCK_BATTERY.md)；它保留原版电池图，只在左侧显示纯白 `NN%`。
- 需要目标设备自己的已校验库存 `HgrmMediaPlayerApp`（SHA-256 `f515f75e...49124`）生成补丁版；没有库存 app 或不能确认来源时不要打补丁，不要用其他设备的 app 代替。
- 三个目标副本都要安装并先备份：
  - `/system/vendor/sony/bin/HgrmMediaPlayerApp`
  - `/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor`
  - `/system/etc/.mod/HgrmMediaPlayerApp_n`
- 应用补丁后保持 `hgrm-bridge-launch.sh` 中的 `QML_XHR_ALLOW_FILE_READ=1`，重启后核对电量文字与 bridge 状态。`_np` 变体当前不参与参考配置。

### 附加：有声读物与逐曲续播（当前参考配置，AI 默认）

- 当前参考机已安装并在设备侧验证；见 [有声读物与逐曲续播](docs/AUDIOBOOKS.md)。该功能不打包进 core 或上面的 overlay 表，由上面的可选安装器写入。
- 它会启用隐藏的 Language Study，顶部增加有声读物入口，并把顶部四个图标排为 `DAC → BT 接收器 → 有声读物 → 网易云`；逐曲续播仅作用于 Language Study 播放器，不影响普通音乐。
- 不要直接刷上游项目的 UPG；上游针对原厂 2.02 并会校验整文件哈希。备份、3.02 字节、qm、resume 库和回退步骤见文档。
- 有声读物页内的分类图标颜色跟随 Walkman One 的 `COL`（`/contents/CFW/settings.txt`）；当前 `COL=2` 对应 `#FF6757`。顶部入口图标保持默认白色。修改后重启，并保留 `QML_XHR_ALLOW_FILE_READ=1`。
- 如安装 resume 模块，检查 `/contents/audiobook-resume/log.txt` 的 `module version 2 started`、`healthy` 和实际续播日志。

### 6. 重启与验证

写入成功后确认 `/system` 恢复只读、文件哈希正确，再按用户授权正常重启。重启后至少检查：

- `/init.remix.rc` 生效、无 Wampy/pstserver；`libqeglfs.so` 仍为库存 hash。
- `HgrmMediaPlayerApp` 运行，映射了 `libzx300_player_bridge.so` 和 `libremix_qml_probe.so`；`appcfg` 的 command 指向 `hgrm-bridge-launch.sh`。
- `/data/player-bridge-guard/healthy` 存在，`/tmp/zx300-walkman-player.sock` 存在；读取 `/r256-status` 确认 bridge 状态。
- 开机动画在 `FullLoading` 后仍显示，并在 `OpenInputContextPlugin` 后自然停止；logcat 中没有 `/xbin/killall` 共享库加载错误。`remix-boot.sh` 不应有提前的 `ctl.stop bootanimation`。
- 网易云播放走库存 PlayerService；音效页读取/修改库存 EffectCtrlDmp，VPT-free；旧 R25.7/PCM 回退已移除。
- 播放没有同名 `.lrc` 的本地曲目，确认歌词页先显示“正在在线获取歌词…”，随后出现同步歌词且同目录生成 `.lrc`；已有 `.lrc` 不得被覆盖。
- 如安装状态栏电量补丁，确认原版电池图仍在、左侧 `NN%` 与 `capacity` 一致，三处 `HgrmMediaPlayerApp` 副本为相同补丁文件。
- WiFi 已部署时检查扫描/连接；未部署时不得把缺少 WiFi 模块误报为 Remix 故障。
- 重启后运行 `python3 tools/install_optional_features.py --check --serial <serial>`；应输出 `RESULT=ADDONS_READY`、`QML_ENTRY=READY`、`QML_XHR_ALLOW_FILE_READ=READY`。若输出 incomplete，先补齐对应 overlay/补丁，不要把缺少的可选功能报告为已安装。
- 完成后再报告 `source_commit`、各文件 SHA-256、备份路径、修改文件、完整 overlay/可选补丁状态、验证结果和未验证项目。

#### 私人漫游功能验收项

私人漫游不是独立安装包，必须使用同一次构建的 `launcher`、`sony-cloud-body.js`、`cloud-music`；目标机需已连接 WiFi 并完成网易云登录。重启后逐项检查，缺一项不得报告为“私人漫游验收通过”：

1. 主页“收藏与发现”顺序为“每日推荐、私人漫游、收藏专辑、我的歌单、发现歌曲”，并且“私人漫游”入口可见、可点击。
2. 播放页更多菜单在非漫游时显示“私人漫游”，漫游中显示“正在私人漫游”和“退出私人漫游”。
3. 若进入前已有普通队列，先记录队列和当前位置。分别从主页和播放页入口开启漫游，均应进入播放页并开始播放；`fmMode=true`、`fmReady=true`，初始推荐队列非空（通常 3 首；接口可能返回更少）。
4. 漫游中只保留播放页和歌词页；底部导航、封面浏览、音效、播放队列入口均不可进入。歌词页可以通过播放页歌词按钮或更多菜单进入，返回键回到播放页，漫游不中断。
5. 播放下方的歌词、封面浏览、音效、播放队列四个图标都存在；只有歌词按钮可用，其余三个置灰且点击无效。播放模式按钮同样置灰，`CloudTransport4.enabled` 为假。
6. “下一首”可切到队列中的下一首推荐；连续跳过时队列会随下一批推荐增长并滚动裁剪，长度始终不超过 8 首；无歌曲列表页弹出。
7. 若漫游队列中出现已经下载且下载音质与当前请求音质匹配的歌曲，封面必须正常显示，不能是空白；该歌曲应直接从本地播放，不重新拉取音频流。
8. 点“退出私人漫游”后：恢复到进入前的普通队列和队列位置；`running=false`，等待 2 秒仍不得自动开始播放；原播放模式恢复。若进入前没有普通队列，也必须停止当前漫游播放。
9. 失败时先核对当前 `launcher`、`sony-cloud-body.js`、`cloud-music` 的哈希是否与本次 overlay 一致；若 QML 只有歌词页可用但队列/封面图标消失，或退出后自动播放，不能报告验收通过。


## 限制与恢复

- 本指南只在本机 NW-ZX300A / Walkman One 01.10 / 当前 B 路线基线上验证；不能据此声称支持原厂机、全新首装或其他机型/固件。
- 本指南不修改 boot/init/qeglfs，也不自动处理 WiFi 模块。完整当前配置的组件来源、WiFi 部署和首装基础见 [当前配置安装资料](docs/CURRENT_INSTALL.md)。
- 源码首装+`finalize` 仍须整链真机验收；当前参考机的 bridge/WiFi 是分段 overlay，不是原厂一键首装包的一部分。
- overlay 回退时使用本次备份覆盖原文件、恢复权限并正常重启；不要删除 `/data/zx300-remix-first` 或旧事务记录。
- 更新前保留旧源码、备份、产物和哈希；下一次更新仍从本 fork 的 `main` 核对，不要回落到历史 Release/tag。
- 禁止复制账号、Cookie、配对密钥、个人音乐、`wpa.conf`、设备备份或日志到仓库或公开位置。
