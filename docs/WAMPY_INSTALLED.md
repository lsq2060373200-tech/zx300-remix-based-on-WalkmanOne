# 已经装过 Wampy 的设备：当前版安装分支

> 适用于已经安装匹配的 **Wampy v1.14.1**、还没有当前 Remix 基线的设备。已有 Remix 基线的设备不要运行 `first_install`，直接按 [AI 更新指南](../Agent_Install_Gudie.md) 做 overlay 更新。
>
> 已经装过 Wampy 时**不要改用** `--bootstrap walkman-one-adb`。无 Wampy 直装会拒绝 `/init.wampy.rc`、Wampy 文件和 Wampy 目录；已经装过 Wampy 的设备应走 Wampy 分支，再由 `finalize` 移除 Wampy。

## 先判断当前状态

```sh
adb shell id
adb shell 'cat /init.wampy.rc'
adb shell 'sha256sum /system/vendor/unknown321/bin/wampy'
adb shell 'test -e /init.remix.rc && echo REMIX_INIT || echo NO_REMIX_INIT'
adb shell 'test -e /data/zx300-remix-first/complete && echo REMIX_INSTALLED || echo NO_REMIX_INSTALL'
```

要求：

- `id` 为 `uid=0(root)`；
- `/init.wampy.rc` 存在，Wampy 二进制 SHA-256 为
  `d9837960e1c17adb9b205c80f36f8513f3c402abae99f598202e3aa6ec61c22d`；
- 没有当前 Remix install/finalized 标记；
- 没有当前 Remix 的 `/system/vendor/rockbox-zx300`、`/data/rockbox-zx300` 或 `/data/zx300-remix-first`。

如果 `adb shell id` 不是 root，先在 Wampy 菜单中开启 root ADB：等待 Sony 数据库就绪，拨动 HOLD 打开 Wampy，再解除 HOLD，选择 **Settings → Misc → Debug → Start ADB daemon (next boot)**，正常重启。不要在刷写过程中断电或拔线。

如果已经看到 Remix 标记或 `/init.remix.rc`，说明设备已有 Remix：**停止使用本文**，改用 overlay 更新，不要运行 `first_install.py` 或 `finalize`。

## 使用当前 release 的 Wampy 分支

当前预发布包见 [v0.4.0-current.20261228](https://github.com/lsq2060373200-tech/zx300-remix-based-on-WalkmanOne/releases/tag/v0.4.0-current.20261228)。它不携带 Wampy 安装器材料，但这不影响已经安装 Wampy v1.14.1 的设备；Wampy 已经在设备上。

先备份个人文件并停止播放。发布包里的 `zx300-remix-full-current-20261228.zip` 可以直接给 Wampy 分支使用，不需要再执行旧 `0.4.0` core 的第一步。

```sh
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL doctor

python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL install \
  ../remix-build/prepared/zx300-remix-full.zip \
  --backup-dir ../remix-backups/my-zx300-wampy
# 先确认 dry-run 通过，并在获得写入授权后追加 --apply
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL install \
  ../remix-build/prepared/zx300-remix-full.zip \
  --backup-dir ../remix-backups/my-zx300-wampy --apply

python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL verify
```

这里的 `doctor/install/verify` **不加** `--bootstrap walkman-one-adb`，默认就是 Wampy 分支。当前 release 的完整包已带入 bridge、WiFi/Cinder、launcher、cloud-music、QML、WebDAV 和当前启动脚本，你不需要再依赖旧 `0.4.0` core 的旧桥接组件。

`verify` 通过后，再执行 Wampy 最终清理：

```sh
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL finalize \
  --backup-dir ../remix-backups/my-zx300-finalize
python3 -B installer/first_install.py --serial YOUR_ADB_SERIAL finalize \
  --backup-dir ../remix-backups/my-zx300-finalize --apply
```

`finalize` 会备份当前 boot/Wampy payload，切到 Remix 自己的 init，删除 Wampy userland，并恢复 Sony 的 `*_vendor` 文件。完成后正常重启。

## finalize 后必须检查 appcfg

Wampy 分支的 first_install 事务会把安装阶段的 `HgrmMediaPlayerApp.appcfg` `command` 设为 `ZX300NativeUI`；当前参考配置需要 `hgrm-bridge-launch.sh`。finalize 不会自动改回 bridge command。

因此 finalize 并重启后，按 [AI 更新指南](../Agent_Install_Gudie.md) 的 appcfg 步骤把 `command` 改为：

```text
/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh
```

保留 `appcfg` 的其他字段并备份原文件。不要只完成 first_install + finalize 就声称 bridge 已生效；重启后确认 `HgrmMediaPlayerApp` 映射了 `libzx300_player_bridge.so` 和 `libremix_qml_probe.so`。

## 如果已经有 Remix 基线

已经有 Remix B 路线基线的 Wampy 设备：

- 不要运行 `first_install`；
- 按 [AI 更新指南](../Agent_Install_Gudie.md) 做当前 overlay 更新；
- Wampy 最终清理不是 overlay 更新的一部分；
- 当前 release 的完整包不是 overlay 安装器，不能直接整包覆盖现有机器。

## 如果设备已有 Cinder/WiFi 数据

当前 Wampy 首装检查要求 `/data/wifi-zx300`、`/data/zx-dav2` 等 data roots 尚不存在，以避免覆盖用户网络配置。若设备已经有这些目录，`doctor` 会停止：

- 不要手工删除 `wpa.conf`、Cinder 或 WebDAV 数据；
- 已有 Remix 基线时按 overlay 指南更新；
- 没有 Remix 基线时，先保留这些目录并人工核对，不要强行套用本文事务。

## 回退

- **finalize 之前**：使用 Wampy 分支的 `first_install.py rollback`。
- **finalize 之后**：`first_install.py rollback` 会拒绝；按 [源码首装](FIRST_INSTALL.md) 的 finalize 备份说明恢复。
- 不要删除 `/data/zx300-remix-first` 或 finalize 备份目录。
- 无 Wampy 直装的 `rollback --bootstrap walkman-one-adb` 不适用于本分支。

## 许可

当前 release 完整包包含 Cinder 的 `wifi/` 组件；该组件按 Cinder 仓库自身说明使用 GPL-2.0，并携带 GPL-2.0 文本、第三方通知和 GPL/LGPL 源码提供说明。当前 WiFi-only 包不包含 Cinder 主程序代码、Cinder 根目录源码归档或 PolyForm Noncommercial 许可；如果以后加入 Cinder 主程序，需要重新按 PolyForm 处理。详见 [Cinder WiFi 组件与许可声明](CINDER_LICENSE.md)。
