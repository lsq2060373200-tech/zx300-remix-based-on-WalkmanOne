#!/usr/bin/env python3
"""Install the current reference configuration's optional Sony app add-ons.

The player must be an NW-ZX300A running Walkman One 3.02 with root ADB and the
already-validated Remix overlay.  Nothing is downloaded from Sony or from the
Audiobooks project.  All editable files are read from the target player, the
battery/audiobook patches are calculated locally, and only changed files are
written back.  No Sony file or stock QM is stored in this repository.

Usage:
    python3 tools/install_optional_features.py --check --serial <serial>
    python3 tools/install_optional_features.py --apply --serial <serial>
    # after the normal reboot:
    python3 tools/install_optional_features.py --check --serial <serial>

The GPL-3.0 loader/resume binaries and their corresponding source live under
resources/audiobook-resume and third_party/zx300-audiobooks respectively.
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import io
import json
import os
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
sys.path.insert(0, str(TOOLS))

import audiobook_patches as patches  # noqa: E402

REMOTE_DIR = "/contents/.zx300-optional"
APP_PATHS = (
    "system/vendor/sony/bin/HgrmMediaPlayerApp",
    "system/vendor/sony/bin/HgrmMediaPlayerApp_vendor",
    "system/etc/.mod/HgrmMediaPlayerApp_n",
)
LIB_INITIAL = "system/vendor/sony/lib/libInitialObject.so"
CAPABILITIES = (
    "system/vendor/sony/etc/default-capability_w_internal.xml",
    "system/vendor/sony/etc/default-capability_w_external0.xml",
    "system/vendor/sony/etc/default-capability_j_internal.xml",
    "system/vendor/sony/etc/default-capability_j_external0.xml",
)
SCREENSHOT = "system/vendor/sony/lib/libScreenshotShared.so"
ORIGIN = "system/vendor/sony/lib/libScreenshotOrigin.so"
RESUME = "system/vendor/sony/lib/libaudiobookresume.so"
QML = "system/vendor/rockbox-zx300/sony-cloud-body.js"
LAUNCH = "system/vendor/rockbox-zx300/hgrm-bridge-launch.sh"
TRANSLATION_DIRS = (
    "system/vendor/sony/translations",
    "system/etc/.mod/lang",
)
QM_NAMES = ("HgrmMediaPlayerApp_en_US.qm", "HgrmMediaPlayerApp_zh_CN.qm")
BASE_QM = tuple(f"system/vendor/sony/translations/{name}" for name in QM_NAMES)

OPTIONAL_APP_PATHS = frozenset({APP_PATHS[1]})
REQUIRED = tuple(p for p in APP_PATHS if p not in OPTIONAL_APP_PATHS) + (
    LIB_INITIAL,
    SCREENSHOT,
) + CAPABILITIES
NEW_LIBS = (ORIGIN, SCREENSHOT, RESUME)


class InstallError(RuntimeError):
    pass


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def find_adb(explicit: str | None) -> str:
    candidates = [explicit, os.environ.get("ADB"), shutil.which("adb")]
    for candidate in candidates:
        if not candidate:
            continue
        path = Path(candidate)
        if path.is_file():
            return str(path)
        found = shutil.which(candidate)
        if found:
            return found
    raise InstallError("adb not found; pass --adb or install platform-tools")


class Device:
    def __init__(self, adb: str, serial: str, verbose: bool = False):
        self.adb = adb
        self.serial = serial
        self.verbose = verbose

    def run(self, *args: str, input_data: bytes | None = None, check: bool = True):
        command = [self.adb, "-s", self.serial, *args]
        if self.verbose:
            print("+", " ".join(shlex.quote(part) for part in command), file=sys.stderr)
        try:
            result = subprocess.run(
                command,
                input=input_data,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                timeout=180,
            )
        except subprocess.TimeoutExpired as exc:
            raise InstallError(f"adb timed out: {' '.join(command)}") from exc
        if check and result.returncode != 0:
            stderr = result.stderr.decode("utf-8", "replace").strip()
            stdout = result.stdout.decode("utf-8", "replace").strip()
            raise InstallError(
                f"adb failed ({result.returncode}): {stderr or stdout or ' '.join(command)}"
            )
        return result

    def shell(self, script: str, check: bool = True) -> str:
        result = self.run("shell", script, check=check)
        return result.stdout.decode("utf-8", "replace").strip()

    def shell_bytes(self, script: str, check: bool = True) -> bytes:
        return self.run("shell", script, check=check).stdout


def resolve_serial(adb: str, explicit: str | None) -> str:
    result = subprocess.run(
        [adb, "devices"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30
    )
    if result.returncode:
        raise InstallError(result.stderr.decode("utf-8", "replace").strip() or "adb devices failed")
    devices = []
    for line in result.stdout.decode("utf-8", "replace").splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            devices.append(parts[0])
    if explicit:
        if explicit not in devices:
            raise InstallError(f"device {explicit!r} is not attached; attached: {devices}")
        return explicit
    env_serial = os.environ.get("ANDROID_SERIAL")
    if env_serial:
        if env_serial not in devices:
            raise InstallError(f"ANDROID_SERIAL {env_serial!r} is not attached; attached: {devices}")
        return env_serial
    if len(devices) != 1:
        raise InstallError(f"need one adb device or --serial; attached: {devices}")
    return devices[0]


def collect_script() -> str:
    targets = " ".join((*APP_PATHS, LIB_INITIAL, *CAPABILITIES,
                        SCREENSHOT, ORIGIN, RESUME, QML, LAUNCH))
    dirs = " ".join(TRANSLATION_DIRS)
    return f"""#!/system/bin/sh
set -eu
B=/system/xbin/busybox
D={REMOTE_DIR}
$B rm -rf "$D"
$B mkdir -p "$D"
cd / || exit 1
for p in {targets}; do
  if [ -e "$p" ]; then echo "$p" >> "$D/input.list"; fi
done
if [ -d system/etc/.mod/lang ] || [ -d system/vendor/sony/translations ]; then
  $B find {dirs} -type f \\( -name HgrmMediaPlayerApp_en_US.qm -o -name HgrmMediaPlayerApp_zh_CN.qm \\) >> "$D/input.list" 2>/dev/null || true
fi
$B sort -u "$D/input.list" > "$D/input.unique"
$B tar -cf "$D/input.tar" -T "$D/input.unique"
$B wc -c "$D/input.tar"
"""


def read_tar(path: Path):
    files = {}
    metadata = {}
    with tarfile.open(path, "r:") as archive:
        for member in archive.getmembers():
            if not member.isfile():
                continue
            name = member.name.lstrip("./")
            if not name or name.startswith("/") or ".." in Path(name).parts:
                raise InstallError(f"unsafe path in device archive: {member.name!r}")
            extracted = archive.extractfile(member)
            if extracted is None:
                raise InstallError(f"cannot read {member.name}")
            files[name] = extracted.read()
            metadata[name] = {
                "mode": member.mode,
                "uid": member.uid,
                "gid": member.gid,
                "mtime": int(member.mtime),
            }
    return files, metadata


def write_tar(path: Path, files: dict[str, bytes], metadata: dict[str, dict], new_meta=None):
    new_meta = new_meta or {}
    with tarfile.open(path, "w", format=tarfile.USTAR_FORMAT) as archive:
        for name in sorted(files):
            info = tarfile.TarInfo(name)
            data = files[name]
            info.size = len(data)
            meta = metadata.get(name) or new_meta.get(name)
            if meta is None:
                raise InstallError(f"no metadata for {name}")
            info.mode = meta["mode"]
            info.uid = meta["uid"]
            info.gid = meta["gid"]
            info.mtime = meta["mtime"]
            info.uname = "root"
            info.gname = "root" if meta["gid"] == 0 else "shell"
            archive.addfile(info, io.BytesIO(data))


def qm_paths(files: dict[str, bytes]) -> list[str]:
    return sorted(
        name for name in files
        if name.endswith(QM_NAMES) and any(name.startswith(d + "/") for d in TRANSLATION_DIRS)
    )


def build_plan(files: dict[str, bytes], with_battery: bool, with_resume: bool):
    changes: dict[str, bytes] = {}
    new_meta: dict[str, dict] = {}
    actions: list[str] = []
    app_results: list[dict] = []
    missing = [name for name in REQUIRED if name not in files]
    if missing:
        raise InstallError("required files missing: " + ", ".join(missing))
    missing_qm = [name for name in BASE_QM if name not in files]
    if missing_qm:
        raise InstallError("base qm files missing: " + ", ".join(missing_qm))

    skipped: list[str] = []
    for name in APP_PATHS:
        if name not in files and name in OPTIONAL_APP_PATHS:
            skipped.append(name)
            continue
        original = files[name]
        variant, features, before = patches.analyze_app(original)
        patched, app_actions, final = patches.patch_app(original, with_battery)
        if patched != original:
            changes[name] = patched
        for action in app_actions:
            actions.append(f"{name}:{action}")
        app_results.append({
            "path": name,
            "variant": variant,
            "before": before,
            "features": sorted(features),
            "actions": app_actions,
            "after": final,
        })

    patched, lib_actions = patches.patch_lib_initial(files[LIB_INITIAL])
    if patched != files[LIB_INITIAL]:
        changes[LIB_INITIAL] = patched
    actions += lib_actions

    for name in CAPABILITIES:
        original = files[name]
        patched, cap_actions = patches.patch_capability(original)
        if patched != original:
            changes[name] = patched
        actions += cap_actions

    qms = qm_paths(files)
    if not qms:
        raise InstallError("no HgrmMediaPlayerApp en_US/zh_CN qm files found")
    changed_qms = 0
    for name in qms:
        original = files[name]
        patched, count, _already = patches.patch_qm(original, name)
        if patched != original:
            changes[name] = patched
        if count:
            changed_qms += 1
    if changed_qms:
        actions.append(f"qms:{changed_qms}")

    resume_ready = False
    if with_resume:
        stock = files[SCREENSHOT]
        stock_hash = sha256(stock)
        loader = (patches.AUDIOBOOK_LIB_DIR / "libScreenshotShared.so").read_bytes()
        module = (patches.AUDIOBOOK_LIB_DIR / "libaudiobookresume.so").read_bytes()
        if sha256(loader) != patches.LOADER_ASSET_SHA256:
            raise InstallError("bundled audiobook loader asset hash mismatch")
        if sha256(module) != patches.MODULE_ASSET_SHA256:
            raise InstallError("bundled audiobook module asset hash mismatch")
        if stock_hash == patches.STOCK_SCREENSHOT_SHA256:
            origin = patches.make_origin(stock)
            changes[SCREENSHOT] = loader
            changes[ORIGIN] = origin
            changes[RESUME] = module
            new_meta[ORIGIN] = {"mode": 0o755, "uid": 0, "gid": 2000, "mtime": int(time.time())}
            new_meta[RESUME] = {"mode": 0o755, "uid": 0, "gid": 2000, "mtime": int(time.time())}
            actions.append("resume:install")
            resume_ready = True
        elif stock_hash == patches.LOADER_ASSET_SHA256:
            if sha256(files.get(ORIGIN, b"")) != patches.ORIGIN_SCREENSHOT_SHA256:
                raise InstallError("loader is installed but libScreenshotOrigin.so is missing or unexpected")
            if RESUME not in files:
                changes[RESUME] = module
                new_meta[RESUME] = {"mode": 0o755, "uid": 0, "gid": 2000, "mtime": int(time.time())}
                actions.append("resume:restore-module")
            resume_ready = True
        else:
            # A reference machine may carry an already-built loader whose hash
            # differs from this rebuild.  Accept it only when the preserved
            # stock library and the resume module prove the installation shape.
            if (len(stock) == 205872
                    and sha256(files.get(ORIGIN, b"")) == patches.ORIGIN_SCREENSHOT_SHA256
                    and RESUME in files):
                resume_ready = True
            else:
                raise InstallError("unsupported libScreenshotShared.so SHA-256")

    qml = files.get(QML, b"")
    launch = files.get(LAUNCH, b"")
    qml_ok = b"openAudiobooks" in qml and b"learningIconClicked" in qml
    xhr_ok = b"QML_XHR_ALLOW_FILE_READ=1" in launch
    return {
        "changes": changes,
        "new_meta": new_meta,
        "actions": actions,
        "app_results": app_results,
        "qms": qms,
        "skipped": skipped,
        "qml_ok": qml_ok,
        "xhr_ok": xhr_ok,
        "resume_ready": resume_ready or not with_resume,
        "with_battery": with_battery,
        "with_resume": with_resume,
    }


def manifest_for(files, plan, serial):
    return {
        "tool": "install_optional_features.py",
        "when": dt.datetime.now().isoformat(timespec="seconds"),
        "serial": serial,
        "apps": plan["app_results"],
        "qms_count": len(plan["qms"]),
        "actions": plan["actions"],
        "changed": {
            name: {"sha256": sha256(data), "size": len(data)}
            for name, data in plan["changes"].items()
        },
        "original": {
            name: {"sha256": sha256(data), "size": len(data)}
            for name, data in files.items()
        },
    }


def print_status(files, plan, prefix=""):
    changed = plan["changes"]
    print(f"{prefix}apps")
    for item in plan["app_results"]:
        state = "->".join(item["features"]) or "stock"
        print(f"{prefix}  {item['path']} variant={item['variant']} before={state} "
              f"actions={','.join(item['actions']) or '-'} after={item['after'][:12]}")
    print(f"{prefix}qms={len(plan['qms'])} changed={sum(1 for p in plan['qms'] if p in changed)}")
    print(f"{prefix}files_to_write={len(changed)}")
    for name in plan["skipped"]:
        print(f"{prefix}SKIPPED_OPTIONAL={name}")
    print(f"{prefix}QML_ENTRY={'READY' if plan['qml_ok'] else 'MISSING'}")
    print(f"{prefix}QML_XHR_ALLOW_FILE_READ={'READY' if plan['xhr_ok'] else 'MISSING'}")
    if plan["actions"]:
        print(f"{prefix}actions=" + "; ".join(plan["actions"]))


def verify_remote(device: Device, files: dict[str, bytes]):
    names = list(sorted(files))
    for start in range(0, len(names), 16):
        batch = names[start:start + 16]
        command = "cd / && /system/xbin/busybox sha256sum " + " ".join(shlex.quote(n) for n in batch)
        output = device.shell(command)
        seen = {}
        for line in output.splitlines():
            parts = line.split()
            if len(parts) >= 2:
                seen[parts[1].lstrip("*")] = parts[0]
        for name in batch:
            expected = sha256(files[name])
            if seen.get(name) != expected:
                raise InstallError(f"post-write hash mismatch for {name}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="read-only; report whether both add-ons are installed")
    mode.add_argument("--apply", action="store_true", help="back up and install missing add-ons")
    parser.add_argument("--serial", help="ADB serial; auto-detected when one device is attached")
    parser.add_argument("--adb", help="path to adb")
    parser.add_argument("--backup-dir", type=Path, help="host backup directory (must not be inside the repository)")
    parser.add_argument("--no-battery", action="store_true", help="do not add the battery-percentage app patch")
    parser.add_argument("--no-resume", action="store_true", help="do not install the per-track resume libraries")
    parser.add_argument("--keep-remote", action="store_true", help="keep /data/local/tmp/zx300-optional for debugging")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    apply = args.apply
    if not args.check and not apply:
        args.check = True

    adb = find_adb(args.adb)
    serial = resolve_serial(adb, args.serial)
    device = Device(adb, serial, args.verbose)
    uid = device.shell("id -u").strip()
    # Sony's id(1) prints the full identity even with -u; BusyBox prints 0.
    if uid != "0" and not uid.startswith("uid=0("):
        raise InstallError("root ADB required")
    cmdline = device.shell("cat /proc/cmdline")
    if "0x21000008" not in cmdline:
        raise InstallError("not an NW-ZX300A (model id 0x21000008 not found)")
    version = device.shell("getprop ro.sony.version")
    if not version.startswith("3.02"):
        raise InstallError(f"unsupported Sony firmware version {version!r}; expected Walkman One 3.02")

    with tempfile.TemporaryDirectory(prefix="zx300-optional-") as tmp:
        tmpdir = Path(tmp)
        collect = collect_script()
        collect_path = tmpdir / "collect.sh"
        collect_path.write_text(collect, encoding="utf-8", newline="\n")
        remote_collect = "/data/local/tmp/zx300-optional-collect.sh"
        device.shell(f"mkdir -p {REMOTE_DIR} && chmod 700 {REMOTE_DIR}")
        device.run("push", str(collect_path), remote_collect)
        device.shell(f"/system/bin/sh {remote_collect}")
        input_tar = tmpdir / "input.tar"
        device.run("pull", f"{REMOTE_DIR}/input.tar", str(input_tar))
        device.shell(f"rm -f {remote_collect}", check=False)
        files, metadata = read_tar(input_tar)
        plan = build_plan(files, not args.no_battery, not args.no_resume)
        print_status(files, plan, "CHECK " if not apply else "PLAN ")
        if not plan["qml_ok"]:
            print("WARNING: installed sony-cloud-body.js lacks the Audiobooks top-row entry; install the current QML overlay.")
        if not plan["xhr_ok"]:
            print("WARNING: hgrm-bridge-launch.sh lacks QML_XHR_ALLOW_FILE_READ=1; the COL colour and battery read may fail.")

        if not apply:
            if plan["changes"]:
                print("RESULT=NOT_READY (run with --apply after user authorization)")
                return 1
            print("RESULT=ADDONS_READY")
            if not plan["qml_ok"] or not plan["xhr_ok"]:
                print("RESULT_CURRENT_LAYOUT=INCOMPLETE")
                if not args.keep_remote:
                    device.shell(f"rm -rf {REMOTE_DIR}")
                return 1
            if not args.keep_remote:
                device.shell(f"rm -rf {REMOTE_DIR}")
            return 0

        if plan["changes"]:
            stamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
            backup = args.backup_dir or (Path.cwd().parent / f"zx300-optional-backup-{stamp}")
            backup = backup.resolve()
            if ROOT in backup.parents or backup == ROOT:
                raise InstallError("backup directory must be outside the source repository")
            backup.mkdir(parents=True, exist_ok=False)
            shutil.copy2(input_tar, backup / "files-original.tar")
            (backup / "manifest.json").write_text(
                json.dumps(manifest_for(files, plan, serial), ensure_ascii=False, indent=2) + "\n",
                encoding="utf-8",
            )
            print(f"BACKUP={backup}")

            output_tar = tmpdir / "patched.tar"
            write_tar(output_tar, plan["changes"], metadata, plan["new_meta"])
            device.shell("mount -o remount,rw /system")
            lib_fix = ""
            if any(name in plan["changes"] for name in NEW_LIBS):
                lib_fix = (
                    f" && /system/xbin/busybox chown 0:2000 {ORIGIN} {SCREENSHOT} {RESUME}"
                    f" && /system/xbin/busybox chmod 755 {ORIGIN} {SCREENSHOT} {RESUME}"
                )
            try:
                device.run("push", str(output_tar), f"{REMOTE_DIR}/patched.tar")
                device.shell(
                    f"cd / && /system/xbin/busybox tar -xf {REMOTE_DIR}/patched.tar"
                    f"{lib_fix} && sync"
                )
                verify_remote(device, plan["changes"])
            except Exception:
                print("INSTALL_FAILED: original files are in the backup; restore before retrying.", file=sys.stderr)
                raise
            finally:
                device.shell("mount -o remount,ro /system", check=False)
                if not args.keep_remote:
                    device.shell(f"rm -rf {REMOTE_DIR}", check=False)
            print("RESULT=APPLIED; normal reboot required before verification")
        else:
            print("RESULT=ADDONS_ALREADY_READY")
        if not args.keep_remote:
            device.shell(f"rm -rf {REMOTE_DIR}", check=False)
    return 0 if plan["qml_ok"] and plan["xhr_ok"] else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (InstallError, ValueError, OSError, tarfile.TarError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        sys.exit(2)
