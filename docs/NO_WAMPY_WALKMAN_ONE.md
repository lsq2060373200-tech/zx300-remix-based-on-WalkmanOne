# 无 Wampy 首装设计：Walkman One + root ADB

> **状态：代码已实现，尚未真机验证。** `tools/remix_boot_image.py --direct`、`first_install.py --bootstrap walkman-one-adb` 的 doctor/install/verify/rollback、boot/appcfg 备份和主机测试已完成；Cinder/boot/真正的 Walkman One 设备仍需第二台真机验收。原有 Wampy 路径保持不变；已有当前 Remix 基线的 B 路线 overlay 更新不需要 Wampy；已经装过 Wampy、尚无 Remix 的设备请走 [Wampy 已安装设备分支](WAMPY_INSTALLED.md)，不要使用本页的无 Wampy 事务。不要在没有备份的实体设备上直接试写 boot。

## 1. 目标与边界

为已经刷入 Walkman One 且已确认 root ADB 的 NW-ZX300A 提供一条不安装 Wampy payload 的 Remix 首次安装路径。

适用：

- NW-ZX300A，Walkman One 01.10 基线；
- `adb shell id` 返回 `uid=0(root)`；
- 没有 Wampy、没有 Remix 的 `init.remix.rc`；
- 系统仍保留库存 qeglfs、Sony 服务和标准 `adbd`；
- 接受 Preloader 级备份和救砖演练。

不适用：

- 原厂纯净机（没有 root ADB 的其他入口）；
- 未确认版本的 Walkman One、其他机型或固件；
- 已有 Remix B 路线的普通 overlay 更新；
- 没有全机备份或不能接受引导分区写入的设备。

## 2. 旧的 Wampy 首装链路

当前物理链路是：

```text
Walkman One boot
  → Wampy boot service
  → Remix wrapper
  → first_install overlay
  → verify
  → finalize: boot init 从 Wampy 切到 Remix init
  → 删除 Wampy payload
```

当前安装器对 Wampy 的依赖不只在“开 ADB”：

- `installer/first_install/layout.py` 固定要求 Wampy 文件哈希；
- `installer/first_install/transaction.py` 要求 Wampy、qeglfs 的 `_vendor` 备份和 Wampy 启动服务；
- `installer/first_install/finalize.py` 用 Wampy 的 boot 镜像作为来源，改写 `init.rc` 后删除 Wampy payload、恢复 Sony vendor 副本；
- 当前 `remix_boot_image.py` 只会把 Wampy initrd 改成 Remix initrd，不能在原厂/ Walkman One initrd 中新增 `init.remix.rc` 和 import。
- 当前安装器还会在覆盖层中写入 Wampy wrapper，并在首装结束前要求它存在。

因此，旧的 Wampy 分支不能直接运行；新的 `--bootstrap walkman-one-adb` 分支单独实现了 ADB 直装事务。

## 3. 新路径：`--bootstrap walkman-one-adb`

已新增一个显式引导类型，而不是让现有命令猜测：

```sh
python3 -B installer/first_install.py prepare \
  --base walkman-one \
  --bootstrap walkman-one-adb \
  --core ../remix-build/core.zip \
  --out ../remix-build/prepared

python3 -B installer/first_install.py --serial <serial> doctor \
  --bootstrap walkman-one-adb

python3 -B installer/first_install.py --serial <serial> install \
  ../remix-build/prepared/zx300-remix-full.zip \
  --backup-dir ../remix-backups/<name> \
  --bootstrap walkman-one-adb

# 取得授权后追加 --apply 才写 boot
```

Wampy 路径保持原样；新模式必须显式选择，不得自动回退到 Wampy。`prepare --bootstrap walkman-one-adb` 不再下载 Wampy 安装器材料。

### 3.1 主机端只检查

在没有授权写入前，先完成：

1. 校验 `adb shell id` 为 root、型号 ID 为 `0x21000008`、Walkman One 版本和当前状态；
2. 确认无 `/init.wampy.rc`、无 `/system/vendor/unknown321/{bin,lib,usr,modules}`、无 Wampy 进程；
3. 确认 Remix 尚未安装，且 `/init.remix.rc` 不存在；
4. 确认 qeglfs 是库存 hash；安装事务会读取 `/emmc@bootimg` 并保存完整 boot 镜像；
5. 安装事务检查 boot 镜像格式、init.rc 的 adbd 启动、当前 init 结构和候选 import 位置；
6. 确认 `/contents` 空间、电量、播放停止和 Preloader 救砖路径；
7. 输出可读报告并停止，不写设备。

### 3.2 生成 Remix 直接启动镜像

已实现 `tools/remix_boot_image.py --direct`，输入是目标机自己的 Walkman One boot 镜像，不是 Wampy boot。当前只做了合成镜像的主机测试，尚未用真机 dump 验证。

目标结果：

- 保留目标机的 Sony 内核和原有 kernel cmdline；
- 展开 ramdisk 的 newc cpio；
- 新增 `init.remix.rc`（内容与 `resources/boot/init.remix.rc` 一致）；
- 在 `init.rc` 中加入唯一、明确的 `import init.remix.rc`；
- 如果已有 `init.wampy.rc` 或 Wampy import，直接失败，不走此路径；
- 不删除 `adbd` 服务；不依赖 Wampy 的 `init.wampy.rc` 或 LD_PRELOAD；
- 重建 cpio、gzip 和 legacy Android/MTK boot header；
- 保持 kernel 字节不变，检查镜像大小不超过 boot 分区；
- 输出 boot 前后 hash、解析摘要、cpio 文件清单、init.rc 差异和剩余空间。

`remix_boot_image.py` 现已包含 newc cpio writer，能在不覆盖已有文件的前提下新增 `init.remix.rc`；主机测试覆盖了元数据往返、Wampy boot 拒绝和幂等构建。

### 3.3 Wampy-free 安装事务

安装层仍需保留当前 overlay 的 Sony 服务、qeglfs、appcfg、bridge、WiFi 和网络文件，但需要独立的 Wampy-free 分支：

- 不要求 Wampy 文件、哈希、`_vendor` 副本或 Wampy boot 服务；
- 不把 Wampy wrapper 写入 overlay；
- 将目标 boot 和 appcfg 备份纳入事务（qeglfs 保持库存，不改写）；
- qeglfs 默认保持库存 hash，不生成 Wampy 的 qeglfs 替换；
- 仍按现有规则暂停播放、停止相关服务、挂载 `/system`、逐文件校验；
- 不在安装阶段写 boot；先完成文件 overlay 和校验；
- 最后写入已校验的新 boot 镜像，写入失败立即写回 boot-before；
- 全流程保留一次性 `stage`/`backup`/receipt，不允许重复事务。

安装器必须明确拒绝：

- boot 镜像里没有可安全修改的 init.rc；
- adbd 启动依赖被破坏；
- 目标包含 Remix init 或 Wampy 残留；
- 目标 boot 与报告中的备份/哈希不一致。

### 3.4 无需 Wampy 的结束阶段

新路径不需要当前 `finalize` 中的 Wampy 清理、Wampy payload 删除或 vendor 副本恢复。结束阶段只做：

1. 核对 overlay 文件与系统只读状态；
2. 核对 boot-new 与 host 传输的 SHA-256 一致；
3. 写入 boot-new，并验证 boot 分区内容；
4. 安装完成标记；
5. 重启后验证 `/init.remix.rc` 被 `/init.rc` import，且没有 `/init.wampy.rc`。

失败时写回 boot-before。若 boot 写入后无法启动且 ADB 消失，进入 Preloader 救砖流程；没有 Preloader 备份和实测通道的设备不得尝试。

## 4. 代码实现范围

已落地到代码：

- `tools/remix_boot_image.py`：直接启动镜像构建/通用 cpio writer（`--direct`）；
- `installer/first_install/direct.py`：Wampy-free 的 doctor、安装、备份、回滚和 verify；
- `installer/first_install/layout.py`：加入 `/data/wifi-zx300`、`/data/zx-dav2` 数据 root；
- `installer/first_install.py`：新增 `--bootstrap walkman-one-adb`，保留默认 Wampy 路径；
- `scripts/package_first_install.py`：当前版 core 可带入 bridge、WiFi/Cinder、WebDAV、launcher、cloud-music、QML；
- 主机测试：`installer/tests/test_direct_install.py` 覆盖脚本生成、Wampy 排除、boot 先备份后写入及回滚顺序。

尚未真机验证：

- direct 事务在真实 Walkman One boot 上的最终写入；
- Preloader 恢复演练；
- 第二台同型号设备验收。

不修改：

- 当前 Wampy 首装路径；
- 原厂纯净机路径；
- 普通 B 路线 overlay 更新。

## 5. 必须先通过的验收

这一路径在第二台真机通过之前只能标为“实验性”，不能写进默认安装指引：

- [ ] 目标 Walkman One root ADB 前后均正常，且没有 Wampy 文件/进程；
- [ ] 新 boot 镜像解析、cpio、init.rc import、adbd 启动检查全部通过；
- [ ] boot 写入前备份可在主机和设备端双向校验；
- [ ] 安装 overlay 后能启动 Remix、Sony UI、bridge、WiFi 和网易云；
- [ ] 当前私人漫游验收项通过；
- [ ] 删除/替换 boot 后可从 Preloader 恢复；
- [ ] 第二台同型号设备重复验证。

## 6. 结论

**代码已实现，但仍不是已验证的一键功能。** boot 镜像构建器、直装事务、备份/回滚和主机测试已完成；关键剩余工作是第二台 Walkman One 真机验收、Preloader 救援演练和对实际 boot dump 的验证。未完成这些之前，不得把生成的包当作已验收首装包发布；已有 root ADB 的 Walkman One 可以按本文命令试验，但必须保留完整备份和救援路径。
