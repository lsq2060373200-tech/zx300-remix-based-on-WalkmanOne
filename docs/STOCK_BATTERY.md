# Stock UI battery percentage

This page describes the battery-only UI patch. It does not use Patchman's
topbar, external QML files, or any other Patchman feature. The normal AI
route installs this together with Audiobooks through
`tools/install_optional_features.py`; the manual script below remains the
battery-only fallback.

## What changes

- `BatteryRemainingImageIcon.qml` keeps Sony's native battery image unchanged
  and places plain white percentage text (`NN%`, including the percent sign)
  to its left, with no box or border. It reads
  `/sys/class/power_supply/battery/capacity` with `XMLHttpRequest`; the
  percentage refreshes every 10 seconds. No custom battery fill or charging
  graphic is drawn.
- `StatusBar.qml` routes Sony's native battery images
  (`stat_sys_battery_full.png`, `level_1..4`, `empty`) through that component.
  Other status icons and all other UI remain unchanged.
- The player launch script must export `QML_XHR_ALLOW_FILE_READ=1`.

The displayed value is Sony's reported capacity. The UI itself does not compute
it from voltage; the capacity comes from the charger driver, which has no
coulomb counter and derives it from terminal voltage. The UI smooths the display
asymmetrically: the first reading seeds it, upward movement is limited to one
point per 10 s of elapsed time, downward movement to one point per poll, and the
display never passes the latest raw value. Load and charger voltage can still
make the estimate approximate.

## Install through the optional-features installer

The current reference deployment runs this after the main overlay, with the
normal backup and user authorization:

```text
python3 tools/install_optional_features.py --check --serial <serial>
python3 tools/install_optional_features.py --apply --serial <serial>
```

`--apply` adds both this battery patch and Audiobooks; pass `--no-battery` to
skip this one. It backs up the three app copies and reports after a normal
reboot. The shared installer accepts both Walkman One 3.02 app variants
(f515... and 40863...). It also derives `libScreenshotOrigin.so` and installs
the Audiobooks libraries only from the target device's own stock files; no
Sony binary is downloaded or committed.

## Build

```text
python tools/apply_stock_battery_patch.py <stock-player> <output-player>
```

For the manual battery-only script, the input must be the stock
`HgrmMediaPlayerApp` with SHA-256:

```text
f515f75e48e84460c18707e5408c6c09c26a77a13deccdee23e220dc81f49124
```

## Install

The player can be restored on boot from the stock app copies on this device.
Patch all three:

- `/system/vendor/sony/bin/HgrmMediaPlayerApp`
- `/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor`
- `/system/etc/.mod/HgrmMediaPlayerApp_n`

Install the output over each file with mode `755`, owner `root:2000`, then
`sync`. The launch script is:

- `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`
- source: `tools/hgrm_bridge_launch_remix_probe.sh`

A reboot is required for the embedded QML changes to take effect.
