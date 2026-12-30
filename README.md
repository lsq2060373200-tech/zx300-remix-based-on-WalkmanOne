# ZX300 Remix（Walkman One 当前配置 fork）

这是 `kai-wu-cortex/zx300-remix` 的 fork，记录并分享一台 NW-ZX300A 的当前源码和功能；基础是上游的 Sony 原生界面、网易云音乐和 WiFi 网络连接。**本 fork 不是上游官方发行版，也不是一键原厂机首装包。**

> 最近状态（2026-12-28）：`0.4.0` core 补档仍保留；无 Wampy 的 Walkman One 直装代码已实现并有主机测试，尚未真机验收，原厂未 root 设备仍不能用这条路径。当前源码 core 可由 `scripts/package_first_install.py` 重新生成，包含当前 bridge、WiFi、launcher、cloud-music、QML 和 WebDAV。当前首装包包含 WiFi 组件；该组件按其上游说明为 GPL-2.0，并携带第三方通知和 GPL/LGPL 源码提供说明；上游主程序及 PolyForm Noncommercial 许可不在本包内。当前 B 路线 overlay 更新不需要 Wampy。参考机已合入离开列表页取消未完成加载、休眠后 WiFi 数据路径自愈和 probe PowerSave 状态补报，以及本地下载/播放队列封面和列表底部的上一页/可修改页码/下一页分页；歌曲/专辑搜索也支持分页；索尼主页第二页下方新增“文件共享”入口，支持 WebDAV 共享，入口内可扫描附近 WiFi 并输入密码连接；WebDAV 根目录已改为并列的 `INTERNAL/` 与 `SDCARD/`，共享期间关闭 WiFi 省电，SD 卡根目录时间显示最新子项时间。当前参考机还合入 8×8 GPU 封面纹理、在线播放封面 240–360px、本地播放 720px、主界面底栏随封面联动、歌词页无接缝和内存优化；每次开机自动清理网易云封面、歌词、数字歌曲元数据和孤儿 `.tmp.*` 临时图缓存。

> **当前 release**：[v0.4.0-current.20261228](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/tag/v0.4.0-current.20261228)。这是正式发布，WiFi 组件按 GPL-2.0 与第三方许可声明处理；上游主程序代码、其 PolyForm 许可和上游根目录源码归档不在附件中。无 Wampy 的直装路径尚未完成第二台真机验收。已经装过 Wampy 的设备请看 [Wampy 已安装设备分支](docs/WAMPY_INSTALLED.md)。

> **首次安装 / 原厂起点**：设备是 Sony 原厂 **2.02**，或准备从原厂重新开始，请先看 [从原厂 2.02 开始安装](docs/INSTALL_FROM_2.02.md)。其中包含 Wampy 与可选 Walkman One 的下载入口、备份和两种安装路线；本页下方主要描述已有 B 路线基线的 overlay 更新。

## 近期更新（2026-12-27）

- **WebDAV 文件共享**：根目录改为并列的 `INTERNAL/`（本机存储）和 `SDCARD/`（SD 卡）；旧 `/MUSIC` 等路径改为 `/INTERNAL/MUSIC`。
- **共享稳定性**：共享期间保持 WiFi 省电关闭，避免设备空闲时不响应 ARP 导致电脑打不开地址；关闭共享后恢复正常省电。
- **SD 卡时间**：`SDCARD` 根目录不再显示 `1980/01/01`，显示 SD 卡内最新子项的时间；文件和子目录保留各自时间。
- **网络与网易云**：移除旧视频入口、蓝牙 PAN 和旧 portable 兼容路径；恢复共享网络熵/时钟状态服务；修复退出网易云后主页入口。
- **播放与轮询**：launcher 切到 Rust-lite；状态通告 `queueRevision/queueCount`，500ms 轮询走 `pulse` 快路径，队列未变时不再重复下发 20 首队列，改善播放专辑后的操作卡顿。
- **搜索内存**：关闭网易云时清空搜索页结果、查询词、候选词、历史并触发 GC；返回上一页的历史行为不受影响。
- **拼音候选**：单字候选按“该读音在词频语料中的使用频率”排序，不再落到 Unicode 部首序；生成脚本为 `tools/build_pinyin_candidates.py`。
- **存储清理**：启动清理新增遗留 `stream-*` 流媒体临时文件；launcher 在新曲目确认播放后回收不再使用的旧 `stream-*`，保留当前流、预取流和正在保存的流。实测 `/contents/.astrapod-zx300/cloud` 从 232.3MB 降到 736KB。设备同时移除旧 QML 备份、旧 UPG 升级包/日志和废弃 PCM 备份。
- **封面预算对齐**：Rust-lite 的 `artPressure` 使用与 C-only 相同的触发阈值（停用 22/32MB、降级 36/46MB），不再因 RSS 提前降级；空闲内存充足时播放页按 360px 解码，降级时 240px。列表缩略图下载也改用 C-only 的调度门限，不再被 `native_memory_busy` 和 `rust_thumb_delay` 额外延迟；当前播放封面的内存保护仍保留。
- **专辑封面复用**：歌曲行携带专辑 ID；收藏/每日推荐/歌单/专辑/搜索歌曲列表和播放队列优先用 `a<专辑 ID>` 共用一个 240px 专辑封面；无专辑 ID 或离线且专辑缩略图尚未缓存时回退旧的歌曲键。播放页/全屏/背景的 480px 完整封面见下一条。
- **音量栏下载进度**：展开音量面板后，在 WiFi 图标左侧（左一项）显示批量下载进度条、“未下载 N”和暂停/继续按钮；`N` 为尚未保存或跳过的曲目数（失败曲目也计入）。下载中按暂停图标暂停，自动暂停时按播放图标继续；手动继续会临时覆盖自动暂停条件，条件解除后恢复自动让路。未展开音量栏或没有批量任务时不显示操作按钮。
- **导航与退出**：网易云主页及根页面左上角不再显示退出键；退出入口只保留设置页的“返回 Sony”。重新进入网易云时底栏固定回到“音乐”页，不再停留在退出前的页面。
- **私人漫游**：主页“收藏与发现”按“每日推荐 - 私人漫游 - 收藏专辑 - 我的歌单 - 发现歌曲”排列，播放页更多菜单也能开启/退出。每批取 3 首，队列只保留当前和下一段小窗口（最多 8 首）；播放到队列剩余不足时自动取下一批并裁剪已播项，不出现歌曲列表，也不断追加成长队列。漫游期间只保留播放页和歌词页，底部导航及其他页面锁定；播放队列、封面浏览、音效入口保留但和播放模式键一样置灰禁用；“下一首”走滚动推荐；退出时恢复进入前的普通队列和队列位置，停止播放且不自动续播；漫游中播放已下载歌曲时优先使用本地歌曲封面，避免专辑封面键缺失导致空白。
- **专辑下载**：专辑页“封面浏览”左侧新增“下载专辑”；确认后批量下载整张专辑，自动在下载目录创建专辑同名子文件夹（非法文件名字符替换为 `_`），音频和歌词保存到该文件夹；下载仍保留内嵌封面。
- **底栏播放条**：底部迷你播放条优先使用已有的列表缩略图 `a<专辑ID>`；没有 `a` 时直接用 `f<专辑ID>` 完整封面兜底，不为了 52px 底栏额外请求 `a`，等正常浏览列表时再生成。
- **专辑完整封面键**：播放页/全屏/背景使用 `f<专辑ID>` 的 480px 完整封面，与列表 240px 的 `a<专辑ID>` 分离（SD 卡不区分大小写，故不用 `A` 以免与 `a` 冲突）。同专辑连续切歌保持同一个封面文件，不复制、不重下、不重新解码；切歌只换歌名/歌词，不换封面键。下载写标签时优先已生成的 `<歌曲ID>.jpg`，缺失则回退 `f<专辑ID>.jpg`，内嵌封面不会因播放页共享而消失。`f` 已存在时批量下载不再额外下载歌曲封面；标签提交成功后删除残留的 `<歌曲ID>.jpg`。开机清理的非离线 `*.jpg` 通配已覆盖这些歌曲封面、`a`/`f` 专辑封面和中断下载留下的临时图。
- **蓝牙与 WiFi 共存**：Sony 蓝牙输出不再关闭 WiFi，可实时在线播放；需在 Sony 中实际连接耳机 A2DP。
- **本地下载**：开机清理不再误删 `cloud/offline` 离线索引；下载索引缺少封面时会从 FLAC 内嵌封面自动生成缩略图，已恢复 6 首旧下载的显示与封面。同一专辑有两首及以上下载时，在“本地下载”列表中以专辑归档行显示（封面取首曲，标注艺人/曲数），点开后查看该专辑曲目；单曲仍按歌曲行显示并保留曲目工具按钮和长按选择，“多选”入口可用，顶层“全选单曲”只选非归档单曲；进入专辑后可选该专辑曲目。索引构建时同时生成专辑分组目录，打开时按页懒加载，不再一次拉取全部曲目；上千首时首屏请求与总曲数无关（分组索引超过 5000 首时回退旧的完整分组加载）。封面浏览使用平铺目录；归档行在异步识别期间不显示单曲删除按钮，避免进入或返回时闪现。
- **精简**：设备上的临时安装包、旧备份和废弃标志已清理，只保留一份并列根目录前的回滚备份。

## 上一轮更新（2026-12-25）

- **播放页封面背景**：在线播放封面改为 240–360px 档位，本地音乐 720px、本地列表 64/96px；本地与实时播放用主封面的 8×8 GPU 纹理完成取色、底部渐隐和渐变遮罩，不再加载第二张背景封面。
- **主界面与歌词页**：主页/搜索等使用 8×8 封面小图，底部导航透明并与主界面一起随封面变色；歌词页沿用 600px 底部遮罩且不再出现接缝。
- **封面加载与分页**：每日推荐、我的歌单、收藏专辑、歌单详情每页 10 条；分页按钮上移到播放栏上方；翻页回到列表顶部；后续封面、歌单封面、队列封面和播放页加载已补齐。
- **内存**：移除本地/实时播放的额外 CPU 取色与背景封面解码，改用同一张封面的 8×8 GPU 纹理；连续切歌 RSS 保持稳定（约 192MB→189MB），不再随时间上涨。
- **切歌封面衔接**：新封面尚未 Ready 时保留上一张已加载封面及其 GPU 取色背景；Canvas 路径同样保留旧图，新图加载完成后再替换。
- **重启缓存清理**：开机 `remix-boot.sh` 会清空网易云封面、歌词、数字歌曲元数据和中断写入留下的孤儿临时图缓存（`*.jpg` / `*.lrc` / `[0-9]*.json` / `*.tmp.*` / `*.tmp`），但排除 `cloud/offline` 下的离线索引；保留 `wave-listening.json`、账号和下载音乐。下载索引缺少封面时自动从已下载 FLAC 的内嵌封面重建缩略图。
- **其他**：搜索歌曲/专辑分页、搜索封面 56px、电池每 10 秒刷新（首次取样后做不对称平滑）、空搜索复位、首次进入封面不闪回；WebDAV 文件共享入口、扫描附近 WiFi 与密码连接保留。

本仓库地址：`https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne`（旧的 `zx300-remix` 路径会重定向到当前仓库）。

## 当前配置与安装范围

参考设备是 **NW-ZX300A + Walkman One 01.10（模型 ID `0x21000008`）+ root ADB + 已有 ZX300 Remix 基线**。当前参考配置不包含蓝牙 PAN；QML 与 launcher 使用 Rust-lite 构建（C-only 仅保留为对照/诊断构建）。参考机运行时使用 Remix 自己的 init 启动，最终系统不运行 Wampy；`libqeglfs.so` 使用库存库，QML 注入使用 Remix 自有 probe；网易云播放通过 `libzx300_player_bridge.so` 复用库存 PlayerService/SoundService，音效由库存 `EffectCtrlDmp` 控制，运行时为 VPT-free；WiFi 使用单独的 WiFi 模块。Wampy 在源码首装阶段仍用于开启 root ADB，`finalize` 后不再参与运行时。

本 fork **已真机验证**的是当前 B 路线参考机及其匹配现有基线上的 overlay 更新。源码首装链（Wampy 引导开启 ADB → `first_install` → `verify` → `finalize`）已实现，但整链尚未完成真机验收；旧 `0.4.0` core 还没有把 bridge 协议 helper、bridge 库、`hgrm-bridge-launch.sh`、WiFi 控制/启动脚本和 WiFi 模块纳入单次事务，当前版 core 则可在 `package_first_install.py` 中显式带入这些组件。原厂机、全新首装、其他机型/固件仍需人工确认，不能当作已验证的一键首装。

### 安装路径

- **从原厂 Sony 2.02 开始（新设备/回原厂后）**：先按 [从原厂 2.02 开始安装](docs/INSTALL_FROM_2.02.md) 核对机型/2.02 并下载 Wampy，或先安装可选 Walkman One 再装 Wampy；取得 root ADB 后进入 [源码首装](docs/FIRST_INSTALL.md)。
- **已有当前 B 路线基线的 overlay 更新（已真机验证）**：按 [AI 更新指南](Agent_Install_Gudie.md) 备份、只读核对并写入指南第 4、5 节的**完整 overlay**（含 WebDAV、脚本/探针和当前 `HgrmMediaPlayerApp.appcfg` 更新）；当前参考配置的两个 Sony app 附加补丁默认由指南的可选安装器写入。不运行首装事务，不修改 boot/qeglfs。
- **Windows/源码首装需要的 core 包（补档）**：上游 `v0.4.0` core 附件已失效，现使用 [补档 `zx300-remix-core-0.4.0.zip`](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/download/v0.4.0-core.20261223/zx300-remix-core-0.4.0.zip)（SHA-256 `8fd661ba0c993cb82e84fa01964ec97f75a262eacf4b8fc8c0aa41df5071fb05`）。用法和旧 EXE 限制见 [核心包补档](docs/CORE_PACKAGE_0.4.0.md)。这补的是安装器所需 core，不代表整机首装已经真机验收。
- **当前版源码 core（不再依赖旧补档）**：用 `scripts/package_first_install.py` 传入当前 native、bridge 和 WiFi 目录后重新打包；当前产物包含 bridge、WiFi、launcher、cloud-music、QML、probe、WebDAV 与当前启动脚本。发布包按 WiFi 组件的 GPL-2.0 与第三方许可证处理，携带 GPL-2.0 文本、第三方通知、许可证文本和 GPL/LGPL 源码提供说明；上游主程序/PolyForm 许可不包含在本包。许可方案见 [WiFi 组件与许可声明](docs/WIFI_LICENSE.md)。当前打包命令和边界见 [无 Wampy 首装设计](docs/NO_WAMPY_WALKMAN_ONE.md)。
- **无 Wampy 的 Walkman One 直装（代码已实现，尚未真机验收）**：已 root 的 Walkman One 可用 `--bootstrap walkman-one-adb` 跳过 Wampy 安装器；先 `prepare --core <当前 core>` 生成完整包，再 `doctor/install`，安装器会从目标机 boot 生成 Remix init 镜像。原厂未 root 机仍不能只靠 ADB 自举；当前路径没有第二台真机验收，不能当作已验证一键包。设计、限制和命令见 [无 Wampy 首装设计](docs/NO_WAMPY_WALKMAN_ONE.md)。
- **主界面电量百分比（当前参考配置，AI 默认）**：由 `tools/install_optional_features.py` 从目标设备的库存 `HgrmMediaPlayerApp` 生成补丁并覆盖三处副本；补丁保留原版电池图，左侧显示纯白 `NN%`；启动脚本需保留 `QML_XHR_ALLOW_FILE_READ=1`。它不在 core 或 B 路线 overlay 表中，不使用 Patchman；也可按 [库存状态栏电量补丁](docs/STOCK_BATTERY.md) 手工生成。
- **近期网易云功能**：直接源、专辑搜索、DSD 扫描、本地 DSD 标签、离开页面取消加载、休眠后 WiFi 数据路径自愈、probe 播放状态补报、播放页息屏时停止主封面解码和红心收藏接口修复已包含在当前 `sony-cloud-body.js`、`cloud-music`、`launcher`、`wifictl.sh` 和 bridge/配套代码中；按 [AI 更新指南](Agent_Install_Gudie.md) 重建并覆盖对应产物即可，没有单独的安装包。
- **本地音乐在线歌词**：本地歌曲缺少同名 `.lrc` 时，播放会按标签曲名、歌手和时长在线匹配网易云歌词，显示并保存同名 `.lrc`；已有 `.lrc` 不覆盖。需要联网，匹配失败时仍显示“暂无同步歌词”；需与同一次构建的 `sony-cloud-body.js`、`launcher` 和 `cloud-music` 一起更新。详见 [网易云曲库说明](docs/NETEASE_LIBRARY.md)。
- **有声读物与逐曲续播（当前参考配置，AI 默认）**：启用隐藏的 Language Study，顶部四个图标排为 `DAC → BT 接收器 → 有声读物 → 网易云`；页内分类图标颜色跟随 Walkman One `COL`，并为 Language Study 播放器提供逐曲续播。由 `tools/install_optional_features.py` 默认安装（含全部 en_US/zh_CN 标签和续播库）；安装、备份、字节和回退见 [有声读物与逐曲续播](docs/AUDIOBOOKS.md)。它不在 core 或 B 路线 overlay 中。
- **删除当前曲（可选功能）**：在播放页选项菜单增加「删除」，原位编辑 stock `NodeTrackSequence<EntryId>` 队列，不进入 All Songs、不重建队列、不重启播放器；队列末尾可按当前播放源继续进入下一播放队列，全库仅一首时删除后返回库首页。需要当前参考 app8 的 QML 资源以及 bridge/HTTP/worker 运行时；安装、启用、验证和回滚见 [删除当前曲（可选功能）](docs/DELETE_CURRENT_TRACK.md)。它不在 core、B 路线 overlay 或 `install_optional_features.py` 默认清单中。
- **源码首装与最终清理（已实现，待完整真机验收）**：按 [源码首装](docs/FIRST_INSTALL.md) 先经匹配的 Wampy 引导开启 root ADB，再安装 core、`verify`，最后用 `finalize` 切换到 Remix-only boot、库存 qeglfs 和 probe 基础层并移除 Wampy payload。完成基础层后，按 [当前配置安装资料](docs/CURRENT_INSTALL.md) 补齐 bridge/WiFi 等当前参考组件。需要独立备份和明确授权；不要对已装 Remix 的机器重复首装。

使用 AI 时，请把 `https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne`、[AI 更新指南](Agent_Install_Gudie.md) 和 [当前配置安装资料](docs/CURRENT_INSTALL.md) 一起提供。AI 必须先读 [AGENTS.md](AGENTS.md) 和指南，核对提交、设备基线、备份和用户授权；没有匹配基线的设备必须停下，不要刷机或覆盖旧事务。AI 默认要构建并安装指南第 4、5 节的**完整 overlay**（包括 WebDAV 的 `zxdav` 与全部脚本），然后运行 `python3 tools/install_optional_features.py --check`；可选补丁缺失时，在取得授权后运行 `--apply`。不能只装 launcher/cloud-music/QML，或跳过可选补丁后报告当前配置完整。

[从原厂 2.02 开始](docs/INSTALL_FROM_2.02.md) · [当前配置安装资料](docs/CURRENT_INSTALL.md) · [AI 更新指南](Agent_Install_Gudie.md) · [源码首装与最终清理](docs/FIRST_INSTALL.md) · [核心包补档](docs/CORE_PACKAGE_0.4.0.md) · [库存状态栏电量补丁](docs/STOCK_BATTERY.md) · [有声读物与逐曲续播](docs/AUDIOBOOKS.md) · [删除当前曲（可选功能）](docs/DELETE_CURRENT_TRACK.md) · [WiFi 组件与许可声明](docs/WIFI_LICENSE.md) · [Wampy 已安装设备分支](docs/WAMPY_INSTALLED.md) · [无 Wampy 首装设计](docs/NO_WAMPY_WALKMAN_ONE.md) · [无 Wampy Issue](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/issues/1) · [构建与依赖](docs/BUILD.md) · [架构与状态](docs/ARCHITECTURE.md) · [Remix QML probe](tools/remix_qml_probe.md) · [PlayerService bridge](tools/native-cloud/WALKMAN_PLAYER_NOTES.md) · [更新停滞时的只读检查](docs/UPDATE_STALLED.md)

## 当前配置的主要功能

| 模块 | 当前内容 |
| --- | --- |
| 启动与注入 | 参考机使用 Remix 自有 init 启动（最终系统无 Wampy）；qeglfs 为库存库，QML 注入由 Remix probe 完成；bridge + probe 由 `hgrm-bridge-launch.sh` 预载；探针为子进程清除 `LD_PRELOAD`；开机动画由 Sony 应用自然停止 |
| Sony 原生界面 | 首页构建网易云入口；有声读物另见 [有声读物与逐曲续播](docs/AUDIOBOOKS.md)，其页面内分类图标跟随 Walkman One `COL`；入口只显示图标；播放页底部按钮居中并调整顺序；状态栏保留原版电池图标，在其左侧用纯白文字显示 `NN%` 电量（不使用 Patchman、不替换原版电池图） |
| 网易云音乐 | 每日推荐、歌曲/专辑搜索、二维码登录与会话保存、收藏、串流播放、离线缓存与清理；专辑艺术家/年份/曲目总数/光盘总数标签、双语 LRC 与实时翻译（下载 LRC 使用 UTF-8 和两位时间戳）；下载音频内嵌封面，不再写独立封面 JPG；专辑元数据缓存、下载进度、本地音乐标签读取，本地音乐浏览器支持 MP3/FLAC/WAV/AIFF/DSF/DFF/M4A/AAC/WMA，读取常见标签/时长并提取内嵌或目录封面；收藏专辑、每日推荐、歌单、搜索等实时列表封面使用 240px 缩略图；本地下载与播放队列也显示封面（内存紧张时以 64px 受限加载）；列表底部的翻页改为上一页/可修改页码/下一页；歌曲/专辑搜索结果也能按页翻看，搜索列表封面使用 56px 缩略图；每日推荐、我的歌单、收藏专辑及歌单详情每页 10 条，其余列表仍为 20 条；歌单封面使用独立封面缓存键；播放队列显示封面；列表分页键上移到播放栏上方；翻页后列表回到顶部；在线列表封面等待缩略图版本确认后再显示，且不会被媒体缩略图任务长期阻塞；在线播放页封面 240–360px；本地音乐播放封面使用 720px 上限；本地专辑列表与本地歌曲列表封面分别限制在 64px/96px；封面与底部背景的渐变加长并更柔和；搜索词为空时点击搜索会复位到未搜索状态；电池百分比每 10 秒读取电池 sysfs，首次取样后做不对称平滑，界面重新显示时立即刷新；支持关闭下一首预缓存；暂停播放时冻结当前流并停止自动缓存；批量下载复用已验证的完整流；操作请求串行排队；播放页支持顺序/循环/随机模式（模式键在“下一首”右侧），底部四个按钮居中且最右为播放队列（底部中间音量按钮已移除）；主页、搜索等非播放页使用当前封面的 8×8 小图，底部导航透明并叠加浅色蒙层，和主界面一起随封面变色；本地与实时流媒体播放页用主封面的 8×8 GPU 纹理取样，并用 ShaderEffect 做底部渐隐/渐变遮罩；切歌等待新封面时临时保留一张 240/360px 旧封面兜底，不额外加载背景封面；顶栏半透明磨砂悬浮栏显示输出、WiFi、缓存环和电池百分比，点击展开灰色磨砂音量面板；退出网易云界面自动断开 WiFi，息屏且未播放一分钟后也断开 WiFi；进入网易云或息屏断开后亮屏恢复时自动连接已保存 WiFi；进入/亮屏时若已有 IP 但网关不通会自动复位 WiFi 芯片并重连；离开列表页会取消或丢弃未完成的加载和错误；播放期间 probe 向 Sony 补报 cloud 播放/暂停状态，禁用 AutoSleep |
| 文件 WebDAV | 索尼主页第二页下方新增“文件共享”图标（文件夹图标正下方最后格）；点击后进入独立文件共享页；页面内可扫描附近 WiFi、输入密码连接，不打开网易云。默认关闭，开启后 WebDAV 根目录为并列的 `INTERNAL/`（本机存储）与 `SDCARD/`（SD 卡）；隐藏设备备份、固件、CFW 等系统目录；关闭页面会停止共享并断开 WiFi。详见 [文件 WebDAV](docs/WEBDAV.md) |
| 播放 / 音效 | `libzx300_player_bridge.so` 在 `HgrmMediaPlayerApp` 内接管库存 PlayerService/SoundService；音效页使用库存 `EffectCtrlDmp` 的 DSEE HX Custom、Dynamic Normalizer、EQ10Band、DC Phase、Vinyl、直接源（Source Direct）；直接源计入网易云独立音效配置，开启时绕过全部 DSP，其他音效开关会关闭直接源；当前为 VPT-free。`network/cloud-player` 是 bridge 协议 helper；旧 C PCM 播放器（`cloud-player.pcm`）与 R25.7 本地 DSEE 回退源码已移除 |
| 曲库刷新 | `sony-db-scan` 在线刷新 Sony MediaStore 曲库，不重启服务框架 |
| USB 大容量存储 | 进入 Sony USB 大容量存储模式时，自动把 SD 卡从 `/contents_ext` 释放并以 LUN1 和内部存储（LUN0）一起导出；退出模式后清空 LUN1，由系统重新挂载 SD 卡。导出期间播放器无法访问 SD 卡，退出后自动恢复。 |
| 网络 | WiFi 管理（WiFi 模块与 `/data/wifi-zx300`，QML 可扫描/连接/忘记网络）；WiFi 组件二进制不提交仓库，发布包按 [WiFi 许可方案](docs/WIFI_LICENSE.md) 附带 GPL-2.0、第三方通知和源码提供说明；休眠后网关检查失败会自动复位芯片并重连已保存网络 |
| AstraPod | **不在本 fork 当前参考配置中**；AstraPod/Rockbox 的上游源码、补丁和旧构建资料仍保留，但当前 B 路线不构建、不运行、不验证 |

在网易云的「音乐」页，点「收藏与发现」下的「每日推荐」。连接 WiFi 或手机热点并登录后，播放器会直接从网易云获取当天为你推荐的歌曲。点歌名播放，也可用「播放全部」或「封面浏览」。推荐超过 20 首时，按现有播放队列容量分页，点「播放本页」播放当前页，在列表底部用上一页/可修改页码/下一页翻页。重新打开「每日推荐」会重新获取列表。

每日推荐的接口与列表结构参考了 [HyPlayer 的 NeteaseCloudMusicAPI](https://github.com/HyPlayer/NeteaseCloudMusicAPI/blob/main/NeteaseCloudMusicApi/CloudMusicApiProviders.cs) 和 [mygo-music-netease](https://github.com/sogud/mygo-music-netease/blob/main/index.js)。播放器复用本机已保存的网易云登录状态，无需部署这两个项目。项目地址也可在「设置 → 关于作者 → 开源致谢」查看。

网易云不再提供音频输出选择；播放路由跟随 Sony 当前输出。音量按输出模式分开：有线写库存 CXD3778GF 的 ALSA `master volume`（0..120），蓝牙用 BtTransmitterService 的 AVRCP 步进并把耳机真实电平回写界面，两种输出各自保留音量。旧输出选择的验证记录见 [音频输出说明](docs/AUDIO_OUTPUT.md)。

网易云播放页点“歌词”或轻点专辑封面，会立即定位当前播放句；换句采用渐变与平滑移动。手动翻看歌词后，停止滚动约 3.2 秒恢复跟随；点歌词可跳转到该句。长按封面仍可查看全屏封面。

当前源码在网易云「设置 → 关于作者」提供项目地址与第三方项目二维码。在线播放和预加载完成并校验通过后，歌曲保存到「设置 → 下载与缓存 → 下载文件夹」所选的位置：默认本机 `MUSIC/NetEase/`，也可以选择 SD 卡 `MUSIC` 或其子目录；SD 卡发布通过目标目录内的临时文件复制并改名，不依赖跨文件系统 `rename`。在 Sony 端更新音乐库后，可按文件夹查看。「设置 → 下载与缓存」可单独关闭“预缓存下一首”，避免预取下一首和手动下载/批量缓存争抢带宽；收藏专辑、每日推荐、歌单、搜索等实时列表的封面改用 240px 缩略图。批量缓存/缓存当前歌曲会复用已经完成并通过校验的当前流、预取流或缓存目录中的完整流（要求音质一致时），不会从 0 重新下载；界面操作会串行排队，前一步未完成时后续操作不再直接丢失。清理临时缓存会停止播放并保留完整歌曲。详见[保存规则与验证方法](docs/NETEASE_LIBRARY.md)。

更多功能见 [Sony 蓝牙耳机输出与锁屏播放](docs/BLUETOOTH_AUDIO.md)、[下载重试与进度恢复](docs/DOWNLOAD_RECOVERY.md)、[封面缓存](docs/COVER_ART_CACHE.md)和[连拼输入与歌词动画](docs/CHINESE_INPUT_AND_LYRICS.md)。文件共享见 [文件 WebDAV](docs/WEBDAV.md)。

60 FPS 是优化目标，并非全界面保证。蓝牙吞吐、视频软解码和图片加载仍会影响帧时间。PCM 所有收发组合、不同耳机/蓝牙设备以及长时间待机并未全部验证。手机扫描可能发现不了当前不可发现的设备；已保存设备可直接重连。

## 给开发者

以下命令是上游完整构建/首装开发参考，不是本 fork 指南中的 overlay 更新步骤。完整部署还需要构建 ARM 程序和校验首装包。

- `patches/astrapod-zx300.patch`：上游旧 AstraPod 适配；当前参考配置不使用，仅保留作上游开发参考。
- `resources/`：原创 Sony 注入界面与网易云 QML、字体和拼音数据；`resources/remix-qml-probe/libremix_qml_probe.so` 是去掉调试信息的探针发布资产（源码 `tools/remix_qml_probe.cpp`，构建见 [Remix QML probe](tools/remix_qml_probe.md)）。
- `tools/`：C/C++ 桥接、音频、显示接管、测帧与构建工具；`tools/remix_boot_image.py` 负责把 Wampy boot initrd 切到 Remix init。
- `tests/`：手势、缓存、音频、账号协议与 QML 回归。
- `installer/`：完整首次安装/回退，以及旧版增量更新入口。

```sh
# AstraPod 不在当前参考配置中；以下为 AstraPod 上游旧构建参考
python3 scripts/fetch_sources.py astrapod
python3 -m unittest discover -s installer/tests -v
```

完整 ARM 编译仍需要建立交叉工具链、匹配的依赖和用户自己设备的厂商运行库；历史构建脚本保留了 `/opt/zx300-toolchain` 等布局。它们不是一键固件生成器。见 [构建与依赖](docs/BUILD.md)、[模块与验证状态](docs/ARCHITECTURE.md)。

## 许可与分发

遵循 [LICENSE](LICENSE) 和各组件上游许可。仓库内 `resources/audiobook-resume` 的续播 loader/模块为 GPL-3.0，对应源码在 `third_party/zx300-audiobooks`；`tools/audiobook_patches.py` 的 QM 编辑部分也改编自该上游并保留 GPL-3.0-or-later；仓库不包含 Sony app、qm 或 `libScreenshotOrigin.so`。

不提供 Sony 签名的整机恢复镜像；引导组件的来源与范围见对应安装说明。发布附件不含个人设备备份、账号、Cookie、配对密钥、个人媒体或私人设备日志。旧本地 DSEE worker（不在当前参考配置中）如构建时，只链接目标设备自带的 Sony 库；仓库不包含这些私有库。Apple 原版图标/字体/固件不随包分发，设备厂商驱动使用匹配设备上的版本。nano 风格保留程序绘制的后备界面，原版素材需要使用者自行提供；外观可能与私人开发版不同。本项目与 Sony、Apple、网易和哔哩哔哩无隶属关系。
