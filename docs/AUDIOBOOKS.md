# 有声读物（Audiobooks）与逐曲续播

> 当前参考配置的可选附加功能；AI 部署默认通过 `tools/install_optional_features.py` 安装，但仍**不打包进 core 或当前 B 路线 overlay 表**。本文记录在参考机 **NW-ZX300A / Walkman One 01.10 / 当前 Remix B 路线** 上已验证的安装方式。  
> 参考机的 Sony app、系统库和 Walkman One `.mod` 文件已经过改机；不要直接套用原厂机或其他固件。上游项目针对原厂 NW-ZX300 2.02，**不要直接刷它的 `NW_WM_FW.UPG`**。

## 这是什么

- 启用 Sony 隐藏的 **Language Study**，在界面中显示为“有声读物 / Audiobooks”。
- 顶部功能区保持四个图标：从左到右为 **DAC → BT receiver → 有声读物 → 网易云**。网易云最右，有声读物紧挨其左。
- 有声读物**页面内的分类图标**颜色跟随 Walkman One 的 `COL` 设置（`/contents/CFW/settings.txt`）；当前 `COL=2` 时为红色 `#FF6757`。顶部入口图标保持默认白色。
- 为 **Language Study 播放器**加入逐曲续播：每首音频独立保存位置，应用重启后仍有效。普通音乐播放器不受影响。

逐曲续播来自 [miloszfalinski/zx300-audiobooks](https://github.com/miloszfalinski/zx300-audiobooks)（GPL-3.0）。仓库不随附 Sony 私有文件，也不重新分发原厂 app；原厂项目中的安装脚本和 resume 源码仍以上游为准。

## 参考机验证结果

- `HgrmMediaPlayerApp` 中隐藏 Language Study 开关已启用；`/contents/LEARNING` 会建立并被曲库扫描。
- 顶部四个功能图标顺序和中文标签已验证。
- `COL=2` 时有声读物页面内分类图标为红色；顶部入口保持白色；QML 实际读取到 `iconColorLoaded=true`、`iconColor=#ff6757`。
- 两首测试音频分别保存到 132 秒和 23 秒；重新播放第一首时确认从 132 秒续播（`confirmed, now at 132000 ms`）。
- 测试音频已删除，测试位置文件已清空；模块重新启动后为 `0 stored positions`。

## 自动安装（AI 默认）

当前参考配置用统一安装器写入，默认同时安装有声读物逐曲续播和主界面电量百分比：

```sh
python3 tools/install_optional_features.py --check --serial <serial>
python3 tools/install_optional_features.py --apply --serial <serial>
# 正常重启后
python3 tools/install_optional_features.py --check --serial <serial>
```

- 要求：NW-ZX300A、Walkman One 3.02、root ADB，已完成当前 overlay。当前 `sony-cloud-body.js` 必须含 `openAudiobooks`/`learningIconClicked` 入口，且 `hgrm-bridge-launch.sh` 保留 `QML_XHR_ALLOW_FILE_READ=1`；脚本只检查并提示，不会自动重建这两个 overlay 文件。
- 安装器先在主机备份 app 三副本、`libInitialObject`、四个 capability、全部 en_US/zh_CN qm、`libScreenshotShared`/已有 origin、续播库和当前 QML/启动脚本，再只写回变化的文件。`--no-battery` 跳过电量补丁；`--no-resume` 只启用模式、不装逐曲续播库。
- 支持库存 app 的 f515… 与 40863… 两个 Walkman One 3.02 变体，以及已经打过其中一项的已知状态；未知 app 会停止，不猜测偏移。原厂 2.02 或其它固件不适用。
- 仓库只分发 GPL-3.0 的 loader/module 二进制和对应源码（`resources/audiobook-resume`、`third_party/zx300-audiobooks`）；`libScreenshotOrigin.so` 由目标机自己的 `libScreenshotShared.so` 仅改内部库名派生，所有 Sony app/qm 都从目标机读取，仓库不含它们。
- 若 `--check` 返回 incomplete，先补当前 overlay 或按本文手工步骤处理；失败时保留备份目录，不要反复刷写。
- 主 app 与 `.mod/HgrmMediaPlayerApp_n` 必须存在；`HgrmMediaPlayerApp_vendor` 缺失时安装器会打印 `SKIPPED_OPTIONAL` 并跳过。

## 安装前备份

备份并保留原件的 SHA-256：

- `/system/vendor/sony/bin/HgrmMediaPlayerApp`
- `/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor`
- `/system/etc/.mod/HgrmMediaPlayerApp_n`
- `/system/vendor/sony/lib/libInitialObject.so`
- `/system/vendor/sony/lib/libScreenshotShared.so`（resume 安装时）
- 四个 `default-capability_*` 文件
- `/system/vendor/sony/translations/HgrmMediaPlayerApp_en_US.qm`
- `/system/vendor/sony/translations/HgrmMediaPlayerApp_zh_CN.qm`
- `/system/etc/.mod/lang/**/HgrmMediaPlayerApp_en_US.qm` 和 `zh_CN.qm`（Walkman One 会从所选 `lang` 样式复制 base qm，需连全部变体一起改）

## 1. 启用隐藏的 Language Study

参考机基线为 Walkman One/3.02，下表中的 app 字节与上游 2.02 项目对应位置相同。**写入前先校验当前文件字节和整文件哈希，不匹配时停止。**

### app 代码补丁

以下修改必须应用到三个 app 副本：

- `/system/vendor/sony/bin/HgrmMediaPlayerApp`
- `/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor`
- `/system/etc/.mod/HgrmMediaPlayerApp_n`

| 偏移 | 原字节 | 新字节 | 作用 |
| --- | --- | --- | --- |
| `0x7e3f1` | `20` | `30` | feature table 中 Language Study 可用 |
| `0x1de9c4` | `80 b5 6f 46` | `01 20 70 47` | `isAvailableLangStudy` 返回 1 |

参考机库存 app 的 SHA-256 为 `f515f75e48e84460c18707e5408c6c09c26a77a13deccdee23e220dc81f49124`；Walkman One 提取包中另一 vendor 变体为 `40863ae94dc956f6c078005efdf4853a274ab5d219686a67d0acbf890a5b8b76`，两者都由上述安装器支持。安装电量或有声读物补丁后 app 哈希会变化，后续再次打补丁必须以当前已匹配的补丁版为基线。

### 库与能力文件

- `/system/vendor/sony/lib/libInitialObject.so`：`0x60f0` 的 `00` 改为 `01`。
- `/system/vendor/sony/etc/` 下以下四个文件在 `</path>` 前加入 `<learning>\LEARNING\</learning>`：
  - `default-capability_w_internal.xml`
  - `default-capability_w_external0.xml`
  - `default-capability_j_internal.xml`
  - `default-capability_j_external0.xml`

### 标签

- 英文 `HgrmMediaPlayerApp_en_US.qm`：`Language Study` → `Audiobooks`。
- 中文 `HgrmMediaPlayerApp_zh_CN.qm`：`语言学习` → `有声读物`。
- 两套都要改 base 和 `/system/etc/.mod/lang` 下所有同名变体；参考机共有 33 个英文和 33 个中文 qm。  
  Walkman One 会在启动时从 `lang/<style>/<mode>/` 恢复 base qm；只改 base 会在下一次启动后失效。

## 2. 顶部图标布局与页内分类图标配色

代码在 `resources/sony-cloud/SonyCloudEntry.qml`：

- 在运行时隐藏原生 Language Study 顶栏图标，用它的按钮图片在第三个槽重绘“有声读物”。
- 保留原 DAC、BT receiver 顺序；网易云移到第四个槽。
- 原生 `learningIconClicked()` 由自定义图标点击调用，因此仍进入 Sony 的 Language Study 页面。

### 跟随 Walkman One 的 COL

QML 在注入后读取：

```text
/contents/CFW/settings.txt
```

（设备通过大容量存储挂到电脑时，对应通常为 `X:\CFW\settings.txt`。）

读取 `COL=` 并按 Walkman One 的对应关系着色：

| COL | 颜色 |
| --- | --- |
| 0 | `#DDDDDD` |
| 1 | `#FFD2B0` |
| 2 | `#FF6757` |
| 3 | `#B1CFE5` |
| 4 | `#AED1B3` |

- 改完 `settings.txt` 后保存（等号后不要留空格），关闭大容量存储并**重启设备**。
- QML 用 `ColorOverlay` 给 Language Study 页面内的五个分类图标（所有歌曲、专辑、演出者、播放列表、最近传送的专辑）套上该颜色；顶部入口图标不着色，和 DAC、BT 等功能图标一样保持默认白色。电池补丁使用的 `QML_XHR_ALLOW_FILE_READ=1` 必须保留，否则读取设置文件会失败。
- 启动时文件不可读时回退到 `#DDDDDD`，并每 3 秒重试一次；存储恢复后会自动更新。
- 当前参考机 `COL=2`，实机这五个分类图标与主界面曲库图标同为红色。

构建和安装 QML：

```sh
python tools/build_sony_cloud_script.py --output <out>/sony-cloud-body.js
# 安装到 /system/vendor/rockbox-zx300/sony-cloud-body.js，644 root:0
```



## 3. 逐曲续播

### 组成

安装到 `/system/vendor/sony/lib`：

- `libScreenshotShared.so`：守护/加载器，替换 Sony 原库；仅在 `HgrmMediaPlayerApp` 进程内运行。
- `libScreenshotOrigin.so`：原 Sony `libScreenshotShared.so`，只改内部库名，保留截图功能。
- `libaudiobookresume.so`：逐曲续播模块。

构建依赖：Zig 0.14.1、QtCore 5.3.2 ARM 头文件、设备和目标库的 `libQt5Core.so.5`、`libc++.so.1.0`、`libcxxrt.so.1`。当前构建使用上游 `tools/resume/src/loader.c` 和 `resume.cpp`；loader 用于保留截图符号并加载模块，模块通过 Qt signal-spy 捕获 `dmpapp::LanguageStudyPlayer`，不接触普通音乐播放器。

### 安装与保护

1. 先备份 `/system/vendor/sony/lib/libScreenshotShared.so`。
2. 写入 loader、改名后的 origin 和 resume 模块，权限 `0755 root:2000`。
3. 重启。模块日志在：

   ```text
   /contents/audiobook-resume/log.txt
   ```

   预期包含：

   ```text
   loader: module started
   resume: module version 2 started, 0 stored positions, Qt 5.3.2
   loader: module healthy after 20 s, guard counter reset
   ```

4. 守护文件为 `/contents/audiobook-resume/starts`。若模块连续两次启动未确认健康，后续启动会停止加载；删除 `starts` 可重新尝试。创建 `disable` 文件可禁用模块加载。
5. 位置保存在 `/contents/audiobook-resume/positions.txt`，按 `entry_id position_ms length_ms saved_at` 记录。

### 验证

- 打开“有声读物 → 所有歌曲”，播放两首音频并分别留出不同进度。
- 切到第二首后返回第一首；日志应出现：
  - `has a stored position`
  - `will seek to ... ms`
  - `confirmed, now at ... ms`
- 目前只对 Language Study 播放器逐曲续播；普通音乐播放器不记录。

## 回退

- 恢复 `/system/vendor/sony/lib/libScreenshotShared.so` 备份，并删除 `libScreenshotOrigin.so` 和 `libaudiobookresume.so`，重启。
- 恢复三个 app 副本、`libInitialObject.so`、四个 capability XML、英文/中文 qm 的原件，重启。
- 只移除图标或颜色逻辑可重新构建 `sony-cloud-body.js`；不要在有未备份系统文件时直接重装上游 UPG。

## 限制

- 本页和当前实现只在参考机 Walkman One/3.02 上验证；不保证原厂 2.02、其他机型、其他 Walkman One 版本或缺少匹配 Sony 库的设备。
- 当前功能未打包进 core，仍由 `tools/install_optional_features.py` 作为当前参考配置的附加项安装；`HgrmMediaPlayerApp` 三处副本、qms 和 resume 库必须备份后再写。
- 上游 resume 模块为 GPL-3.0；若二次分发其二进制或源码，请保留上游许可证和来源说明。
- 当前参考 QML bundle 不再包含蓝牙 PAN。
