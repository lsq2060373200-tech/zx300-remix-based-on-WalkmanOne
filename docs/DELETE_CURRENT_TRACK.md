# 删除当前曲（可选功能）

> 可选功能，不属于 core，也不在 B 路线 overlay 的固定文件中；不随主安装器默认部署。  
> 验证环境：NW-ZX300A、Walkman One 3.02、root ADB、当前可用的 Remix B 路线基线（包含 PlayService bridge、QML probe、`libremix_qml_probe.so`、QML file-read）。当前参考 app8 的 SHA-256 为 `14106820c3f9715abeb948d309052b4c1f6066d07acbab48153e447ba53174f3`。

## 功能

- 在原生播放页（`MusicPlayer`）右下角选项菜单追加一行「删除」，带垃圾桶图标；其他页面不提供删除入口。
- 删除的是当前播放的本地曲目文件及歌词文件，不删除网易云收藏、临时缓存或其它曲目。
- 不进入 All Songs，不重建播放队列，不重启播放器进程。
- 删除前先切换到队列下一首；队列末尾按原厂播放源继续进入下一个文件夹/专辑/随机/艺术家队列。
- 队列节点在原厂 `NodeTrackSequence<EntryId>` 中**原位编辑**，保留当前队列来源；删除完成后刷新高层计数与缓存。
- 全库仅一首时，不要求下一首：暂停当前曲、删除文件/数据库、移除最后一个队列节点、清空缓存，然后直接返回库首页。
- 使用 MTPDB 增量删行，不运行全量扫描。

## 原理

### 1. QML 入口与状态层

- [OptionMenu.qml](../resources/native-delete/OptionMenu.qml)：在原厂选项菜单模型中追加 `index = -7777` 的「删除」行；播放页判断由 `omIsPlayerMenu()` 负责。该行使用 `/contents/ZX300-Remix/ic_trash.png`。
- [StatusBar.qml](../resources/native-delete/StatusBar.qml)：在状态栏对象上提供 `wmDelBox = true`、`wmStart()`、`wmGet()`、`wmShow()` 和全屏状态层。
  - 点击「删除」后请求 `GET /del`。
  - 收到 `QUEUED` 后每 400 ms 轮询 `/delstat`，最长等待 300 秒；结果覆盖层显示「正在删除」「已删除」「删除失败」「删除超时」。
- 两个 QML 文件已经嵌入当前参考 app8；不是运行时加载的外置 QML。安装时需要在 app8 的 QRC 资源中保留这两份 patch。

### 2. 本地 HTTP 服务

- [remix_httpd.rs](../resources/native-delete/remix_httpd.rs) 编译为 `/system/vendor/rockbox-zx300/network/remix-httpd`，监听 `127.0.0.1:8765`。
- 接口只有：
  - `GET /ping`：返回 `PONG`。
  - `GET /delstat`：返回 `/contents/ZX300-Remix/delstat` 的状态。
  - `GET /del`：检查 `/contents/ZX300-Remix/delete-enabled`、扫描标记 `/db/MTPDB.dat.scanning1` 和 `.delete.lock`；通过后 fork/exec worker 并返回 `QUEUED`。
- worker 把进度写到 `/contents/ZX300-Remix/delstat`，日志在 `/contents/ZX300-Remix/delete.log`。
- 启动脚本 `/system/vendor/rockbox-zx300/remix-boot.sh` 在 launcher 之前启动它：

```sh
if test -x /system/vendor/rockbox-zx300/network/remix-httpd; then
    /system/xbin/busybox setsid /system/vendor/rockbox-zx300/network/remix-httpd </dev/null >/tmp/zx300-remix-httpd.log 2>&1 &
fi
```

### 3. 删除 worker

[remix-delete-worker.sh](../resources/native-delete/remix-delete-worker.sh) 的主流程：

1. 通过 MediaStore 服务的已打开文件描述符取得当前曲目路径。
2. `STOCKMARK`：在 bridge 中记录当前队列节点的 node id 与 `EntryId`。
3. 发送 WMPORT `KEY_NEXTSONG (163)`，等待 MediaStore 当前文件切换（最多 6 秒）。
4. 如果没有下一首，读取本地曲库计数：
   - 计数为 1：暂停当前曲，不要求 next，继续删除当前曲；
   - 计数不为 1：安全失败 `FAIL no_next`，不删除。
5. 删除音频文件和同名歌词；调用 `remix-dbdel` 增量删除 MTPDB 行；调用 `remix-local-index` 重建本地索引。
6. `STOCKREMOVE`：删除记录的旧队列节点，更新节点号、虚拟序映射、当前 path，并写缓存。
7. 调用 QML 探测触发播放页的高层计数刷新；全库仅一首分支最后点击 `FunctionTopButton` 返回库首页。
8. 通过 `delstat` 写 `DONE` 或 `FAIL`。

### 4. Stock 队列为什么可以原位改

ZX300 的 stock 队列不是 `libPlayerServiceClientUtil` 导出的 `NodeTrackSequence<UriInfo>`，而是 app 内实例化的 `NodeTrackSequence<EntryId>`：

- `Node<EntryId>` 为 20 字节：`+0` 子容器、`+4` 物理下标、`+8` parent、`+0xc` node id、`+0x10` `ContentsDBEntryId`。
- 容器包含节点向量、12 字节虚拟序映射向量等；节点的实际排列与虚拟顺序不是简单的同一数组。
- 队列回调对象位于 sequence `+0x38`，由 `+0x48` 指向；EditNode 通知走回调 vtable `+0x18`。

[bridge](../tools/player-bridge/zx300_player_bridge.cpp) 的 `STOCKMARK`、`STOCKREMOVE`、`STOCKCACHE` 直接操作这棵树：

- 删除旧节点时同步修改节点向量和映射向量，重算后续节点下标；
- 正常切到下一首后删除旧节点，当前 path 仍指向新曲；
- 队列末尾已经切到下一个播放队列时，旧 node id 会消失：bridge 再按记录的 `EntryId` 在新队列查找；找到就删掉，找不到就视为队列已经换源，直接把新队列写回缓存并返回成功；
- 当前节点是队列最后一个时，把 sequence 当前 id 置 0、清空 path，写出 75 字节的空队列缓存；
- 每次成功删除会更新 `/cache/MusicPlayerNode.json`，覆盖 `/cache/MusicPlayerNode.json.remix.tmp` 后原子替换。

### 5. 高层计数刷新

bridge 更新低层节点后，高层 QML 的 `currentry_playtrack_num` / `total_playtrack_num` 不会自动刷新。worker 通过 [remix-queue-sync.js](../resources/native-delete/remix-queue-sync.js) 点击播放页中间可见的播放控件，让 app 重新计算计数：

- 不是切歌，不改变播放/暂停状态；
- 只提供删除动作的 `MusicPlayer` 页会执行。

[remix-queue-home.js](../resources/native-delete/remix-queue-home.js) 在真正清空全库最后一首后点击 `FunctionTopButton`，返回 `MusicPlayerTop`。

### 6. 队列源上下文

- `/cache/MusicPlayerNode.json` 只保存曲目节点，不保存“这个队列来自哪个文件夹/专辑/艺术家”的过滤上下文。
- 在 UI 里选择文件夹/专辑/艺术家后，stock 的末端切队列逻辑可用；从缓存恢复出来的静态队列末端会绕回本队列。当前版本按用户确认保留这个行为，不需要修改。
- 删除当前曲（不在队列末端）不会改变队列源；需要重新启用文件夹/专辑链时，在 UI 中重新选择一次源即可。

## 文件清单

| 用途 | 目标路径 | 来源 / 说明 |
|---|---|---|
| app8 QML 补丁 | `/system/vendor/sony/bin/HgrmMediaPlayerApp`、`HgrmMediaPlayerApp_vendor`、`/system/etc/.mod/HgrmMediaPlayerApp_n` | 当前参考 app8 已包含删除菜单；不含 Sony 原厂文件的分发 |
| bridge | `/system/vendor/rockbox-zx300/libzx300_player_bridge.so` | [桥接源码](../tools/player-bridge/zx300_player_bridge.cpp) |
| HTTP 服务 | `/system/vendor/rockbox-zx300/network/remix-httpd` | [remix_httpd.rs](../resources/native-delete/remix_httpd.rs) |
| bridge 客户端 | `/system/vendor/rockbox-zx300/network/remix-bridge-ctl` | [remix_bridge_ctl.rs](../resources/native-delete/remix_bridge_ctl.rs) |
| worker | `/system/vendor/rockbox-zx300/network/remix-delete-worker.sh` | [remix-delete-worker.sh](../resources/native-delete/remix-delete-worker.sh) |
| 本地索引 | `/system/vendor/rockbox-zx300/network/remix-local-index` | 当前 Remix 构建产物 |
| MTPDB 增量删除 | `/system/vendor/rockbox-zx300/network/remix-dbdel` | [remix_dbdel.rs](../resources/native-delete/remix_dbdel.rs) |
| 歌词清理 | `/system/vendor/rockbox-zx300/network/remix-clean-lyrics.sh` | [remix-clean-lyrics.sh](../resources/native-delete/remix-clean-lyrics.sh) |
| 高层计数刷新 | `/system/vendor/rockbox-zx300/network/remix-queue-sync.js` | [remix-queue-sync.js](../resources/native-delete/remix-queue-sync.js) |
| 返回库首页 | `/system/vendor/rockbox-zx300/network/remix-queue-home.js` | [remix-queue-home.js](../resources/native-delete/remix-queue-home.js) |
| 删除图标 | `/contents/ZX300-Remix/ic_trash.png` | [ic_trash.png](../resources/native-delete/ic_trash.png) |
| 启用门控 | `/contents/ZX300-Remix/delete-enabled` | 空文件；安装后创建才允许 `/del` |
| 自启 | `/system/vendor/rockbox-zx300/remix-boot.sh` | 需包含上面的 httpd 启动片段 |

当前参考部署 hash：

- app8：`14106820c3f9715abeb948d309052b4c1f6066d07acbab48153e447ba53174f3`
- bridge：`4c006cd4dd352090e6a3999751976dbfd79fff7a1f05fdcda83e72457eed55ea`
- httpd：`e592b4690e502aca64a0ccefdaedd3d57fd6fe11a096cc6a2a8530184d1df8e9`
- worker：`98721767b31e415a3dc211c20cba33edfcfaa3e78d2a8bf820d6df14acb311ba`
- bridge 客户端：`8404921634793ad6fa02cdc610a9d54747c5bbb7903e0a64018d93c3f8c9bac7`
- queue-sync：`4bb3f182b69091fb7179be0faf0ea67a5553859f79faaf0510a906fa40e4612b`
- queue-home：`debd3516e507352f88aba32236a7bc035ffd3a1c93017d61a7f74f8f2e046f10`

## 安装方法（当前参考基线）

### 1. 准备

1. 确认设备是 NW-ZX300A / Walkman One 3.02，root ADB 可用，已有可用 Remix B 基线（PlayService bridge、QML probe、launcher 和 `QML_XHR_ALLOW_FILE_READ`）。
2. 将三份 app8、bridge、worker、httpd 和 `remix-boot.sh` 备份到**宿主机**。设备 `/data` 只有约 35 MB，三份 app8 不能互相覆盖地备份到同一个文件名，也不要全部塞进 `/data`：

```sh
mkdir -p delete-current-backup
adb -s <serial> pull /system/vendor/sony/bin/HgrmMediaPlayerApp delete-current-backup/HgrmMediaPlayerApp
adb -s <serial> pull /system/vendor/sony/bin/HgrmMediaPlayerApp_vendor delete-current-backup/HgrmMediaPlayerApp_vendor
adb -s <serial> pull /system/etc/.mod/HgrmMediaPlayerApp_n delete-current-backup/HgrmMediaPlayerApp_n
adb -s <serial> pull /system/vendor/rockbox-zx300/libzx300_player_bridge.so delete-current-backup/libzx300_player_bridge.so
adb -s <serial> pull /system/vendor/rockbox-zx300/network/remix-httpd delete-current-backup/remix-httpd
adb -s <serial> pull /system/vendor/rockbox-zx300/network/remix-delete-worker.sh delete-current-backup/remix-delete-worker.sh
adb -s <serial> pull /system/vendor/rockbox-zx300/remix-boot.sh delete-current-backup/remix-boot.sh
```

### 2. app8 的 QML 资源

当前参考 app8 hash 已包含删除菜单和状态层；若设备上的 app8 不是这个 hash，需要从当前参考构建取得带 QML 补丁的 app8，或按当前版本 QRC 槽位替换：

- QRC tree / names / data：`0x5e0356 / 0x5e0dc8 / 0x5e2bfe`
- `components/menu/OptionMenu.qml` slot 2896
- `components/StatusBar.qml` slot 2448
- `window/PlayerWindow.qml` slot 2361（保持 stock，不能再使用旧的 All Songs 队列重锚控制器）

[qrc_repack.py](../tools/qrc_repack.py) 可以按槽位替换资源：

```sh
python tools/qrc_repack.py replace HgrmMediaPlayerApp app.optionmenu \
  --tree 0x5e0356 --names 0x5e0dc8 --data 0x5e2bfe \
  --path components/menu/OptionMenu.qml \
  --file resources/native-delete/OptionMenu.qml

python tools/qrc_repack.py replace app.optionmenu app.deleteui \
  --tree 0x5e0356 --names 0x5e0dc8 --data 0x5e2bfe \
  --path components/StatusBar.qml \
  --file resources/native-delete/StatusBar.qml
```

不同 app8 版本的表地址和槽位可能不同，不能直接套用；写入前三份 app8 必须同时更新，并恢复 `0755`、`0:2000` 权限，然后把 `/system` 挂回只读。

### 3. 部署运行时文件

以 root 写入 `/system` 前先挂载读写，结束后挂回只读。至少需要：

```sh
/system/xbin/busybox mount -o remount,rw /system

# app8 三份副本（当前参考 hash）
# 拷贝到以下三个路径并 chmod 755 / chown 0:2000
#   /system/vendor/sony/bin/HgrmMediaPlayerApp
#   /system/vendor/sony/bin/HgrmMediaPlayerApp_vendor
#   /system/etc/.mod/HgrmMediaPlayerApp_n

# bridge 和本地 HTTP 服务
#   /system/vendor/rockbox-zx300/libzx300_player_bridge.so
#   /system/vendor/rockbox-zx300/network/remix-httpd

# 运行时脚本/工具（均放到 /system/vendor/rockbox-zx300/network/）
#   remix-bridge-ctl
#   remix-delete-worker.sh
#   remix-local-index
#   remix-dbdel
#   remix-clean-lyrics.sh
#   remix-queue-sync.js
#   remix-queue-home.js

/system/xbin/busybox mount -o remount,ro /system
```

权限：bridge、httpd、`remix-bridge-ctl`、worker、`remix-local-index`、`remix-dbdel`、`remix-clean-lyrics.sh` 需要可执行；QML/JS 文件 `0644`；脚本和二进制建议保持系统所有者的原有 uid/gid。

确认 `/system/vendor/rockbox-zx300/remix-boot.sh` 已有第 2 节的 httpd 启动片段；如果没有，在 `/system/vendor/rockbox-zx300/launcher` 之前加入。

### 4. 启用

```sh
adb -s <serial> shell '
  /system/xbin/busybox mkdir -p /contents/ZX300-Remix
  # 先将 ic_trash.png 拷到 /contents/ZX300-Remix/ic_trash.png
  : > /contents/ZX300-Remix/delete-enabled
'
```

`ic_trash.png` 必须在启用前存在；否则选项菜单中的删除行图标不完整。没有 `delete-enabled` 时，点击删除会得到 `FAIL not_ready`，这是有意的门控。

### 5. 重启与验证

1. 正常重启。
2. 确认 HTTP：

```sh
adb -s <serial> shell '/system/xbin/busybox wget -qO- http://127.0.0.1:8765/ping'
# PONG
```

3. 确认 bridge：

```sh
adb -s <serial> shell 'echo STATUS | /system/vendor/rockbox-zx300/network/remix-bridge-ctl'
# OK ...
```

4. 在播放页打开选项菜单，应能看到带垃圾桶图标的「删除」；点击后应显示删除过程。
5. 首次真实删除前请备份曲目；删除文件不可撤销。

## 停用与回滚

- 临时停用：删除 `/contents/ZX300-Remix/delete-enabled`，菜单仍在但 `/del` 返回 `FAIL not_ready`。
- 完整卸载：删除 `delete-enabled` 和 `/contents/ZX300-Remix/ic_trash.png`；恢复备份的 app8、bridge、httpd、worker、`remix-boot.sh`；删除新增的 `remix-queue-sync.js`、`remix-queue-home.js` 等文件；重启。
- 不要删除 `/cache/MusicPlayerNode.json` 作为正常卸载步骤；它属于当前播放队列缓存。
- 本功能没有修改网易云账号、收藏或下载目录。

## 已知限制

- 本功能依赖当前参考 app8 的 QML；不同 app8 版本的 QRC 槽位/资源表不能盲目替换。
- 旧版 All Songs 重锚控制器已从当前 app8 的 `PlayerWindow` 资源中移除；不要把旧的 `PlayerWindow.qml` 或旧 app8 再装回来，否则会查询已经移除的 `/nextreq`/`/ack`。
- 缓存恢复后的静态队列没有队列来源上下文；末端「下一首」会在本队列内绕回，需要重新在 UI 中选择文件夹/专辑/艺术家后才有下一播放队列链。
- 「全库仅一首」分支依赖本地索引计数为 1；该真实单曲库场景尚未做端到端破坏性测试，空队列 bridge/缓存/返回库首页链路已用 1 首静态队列验证。
- 队列末尾且本地曲库不止一首、又没有可用下一队列时，worker 仍会安全返回 `FAIL no_next`，不删除文件。
