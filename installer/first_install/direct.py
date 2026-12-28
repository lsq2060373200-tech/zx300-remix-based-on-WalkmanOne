"""Wampy-free first install for Walkman One devices with root ADB.

The target must already run Walkman One with root ADB, no Wampy boot/payload,
stock libqeglfs, and no existing Remix roots.  The host builds a direct Remix
boot image from the target's own boot partition, installs the current overlay,
and writes the verified boot image as the last step.
"""
from pathlib import Path
import hashlib
import io
import json
import os
import re
import shlex
import tarfile
import tempfile
import time
import zipfile

from .archive import inspect, file_sha
from .layout import (MODEL_IDS, HASHES, ROOTS, SYSTEM_FILES, WAMPY, APPCFG,
                     QEGLFS, QEGLFS_STOCK_SHA256, RADIO_MD5)
from remix import B, require

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1]
STATE = '/data/zx300-remix-direct'
BACKUP_ROOT = '/contents/ZX300-Remix-Direct-Backups'
DIRECT_MARKER = '/data/zx300-remix-direct/complete'


def _boot_tool():
    import sys
    tools = str(SRC / 'tools')
    if tools not in sys.path:
        sys.path.insert(0, tools)
    import remix_boot_image
    return remix_boot_image


def _boot_device(d):
    boot = d.shell(B + " awk '$1 == \"bootimg\" {print $NF}' /proc/dumchar_info").strip()
    require(re.fullmatch(r"/dev/(?:block/)?[A-Za-z0-9_.-]+", boot) is not None,
            'Cannot uniquely identify the boot partition')
    return boot


def check(d, fresh=True):
    require(d.shell(B + ' id -u') == '0',
            'Enable root ADB on Walkman One first; this path does not use Wampy')
    line = d.shell('cat /proc/cmdline')
    ids = re.findall(r'(?:^|\s)icx_pm_helper.icx_modelid=(0x[0-9a-fA-F]+)(?=\s|$)', line)
    require(len(ids) == 1 and ids[0] in MODEL_IDS,
            'Unsupported physical model; do not override the guard')
    for p, h in HASHES.items():
        require(d.shell(B + ' sha256sum ' + p).split()[0] == h,
                'Unsupported firmware/API build: ' + p)
    qeglfs = d.shell(B + ' sha256sum /' + QEGLFS).split()[0]
    require(qeglfs == QEGLFS_STOCK_SHA256,
            'Walkman One stock libqeglfs is required for the Wampy-free path')
    for p in ['/init.wampy.rc', '/' + WAMPY, '/system/vendor/unknown321']:
        require(d.shell('test ! -e ' + shlex.quote(p) + ' && test ! -L ' + shlex.quote(p)),
                'Wampy must not be installed for this bootstrap path')
    for p, h in RADIO_MD5.items():
        require(d.shell(B + ' md5sum ' + p).split()[0] == h,
                'Unsupported Bluetooth firmware: ' + p)
    mounts = d.shell('cat /proc/mounts')
    require(any(x.split()[1] == '/system' and 'ro' in x.split()[3].split(',')
                for x in mounts.splitlines() if len(x.split()) > 3),
            '/system must be read-only')
    d.shell('test -r /system/lib/libMali_linux.so')
    d.shell(B + ' --list | ' + B + ' grep -qx flock')
    if fresh:
        for n in ROOTS + SYSTEM_FILES + [STATE.lstrip('/'), 'data/zx300-remix-first',
                                         'init.remix.rc', 'data/rockbox-zx300']:
            d.shell('test ! -e /' + n + ' && test ! -L /' + n)
        cfg = d.shell('cat /' + APPCFG)
        require(cfg.splitlines().count('command: HgrmMediaPlayerApp') == 1,
                'Unexpected Sony launch configuration')
    print('Wampy-free target:', MODEL_IDS[ids[0]], ids[0],
          '; root ADB, stock qeglfs and no Wampy: PASS')
    return ids[0]


def _payload_names(m):
    return [n for n in m['files'] if n != WAMPY]


def _stage_tar(bundle, m, receipt, out):
    with zipfile.ZipFile(bundle) as z, tarfile.open(out, 'w:gz', compresslevel=3) as tar:
        def add(name, data, mode=0o644):
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mode = mode
            tar.addfile(info, io.BytesIO(data))
        sums = []
        for n in _payload_names(m):
            spec = m['files'][n]
            add('payload/' + n, z.read('payload/' + n), spec['mode'])
            sums.append(spec['sha256'] + '  payload/' + n + '\n')
        add('payload.sha256', ''.join(sums).encode())
        add('receipt.json', json.dumps(receipt).encode())
    return out


def _file_checks(m):
    out = []
    for n, s in m['files'].items():
        if n == WAMPY:
            continue
        out.append(f'$B chmod {s["mode"]:o} /{n}\n'
                   f'test "$($B sha256sum /{n} | $B cut -d " " -f1)" = {s["sha256"]}\n')
    return ''.join(out)


def script(stage, backup, m, bootdev, boot_new_sha, boot_new_size,
           boot_before_sha, appcfg_sha, model_id):
    """Build the device-side direct install script."""
    roots = ''.join(f'$B mkdir -p /{n}\n$B cp -R "$STAGE/payload/{n}/." /{n}/\n'
                    for n in ROOTS)
    system = ''.join(f'$B cp "$STAGE/payload/{n}" /{n}\n' for n in SYSTEM_FILES)
    checks = _file_checks(m)
    return f'''#!/system/xbin/busybox sh
set -eu
B={B}
STAGE={shlex.quote(stage)}
BACKUP={shlex.quote(backup)}
BOOTDEV={shlex.quote(bootdev)}
BOOT_NEW_SHA={boot_new_sha}
BOOT_NEW_SIZE={boot_new_size}
BOOT_BEFORE_SHA={boot_before_sha}
APPCFG_SHA={appcfg_sha}
STATE={STATE}
LOCK=/data/zx300-remix-direct.lock
umask 077
test "$($B id -u)" = 0
$B grep -Eq '(^| )icx_pm_helper.icx_modelid=0x(2300000[467]|21000008)( |$)' /proc/cmdline
for f in /proc/asound/card0/pcm*p/sub0/status; do test "$($B cat "$f")" = closed; done
test ! -e /tmp/zx300-ui
exec 9>"$LOCK"
$B flock -n 9
mounted=0
changed=0
boot_written=0
success=0
cleanup() {{
    rc=$?
    trap - EXIT HUP INT TERM
    set +e
    if test "$changed" = 1 && test "$success" = 0; then
        if test "$boot_written" = 1; then
            $B dd if="$BACKUP/boot-before.img" of="$BOOTDEV" bs=1048576 || rc=1
            $B sync
        fi
        if test "$mounted" = 0; then
            $B mount -o remount,rw /system && mounted=1 || rc=1
        fi
        $B cp -p "$BACKUP/appcfg" /{APPCFG}.remix-restore && \
            $B mv /{APPCFG}.remix-restore /{APPCFG} || rc=1
        $B chmod 644 /{APPCFG} || rc=1
        for n in {' '.join(shlex.quote(n) for n in ROOTS + SYSTEM_FILES)}; do
            $B rm -rf "/$n" || rc=1
        done
        $B rm -rf /data/rockbox-zx300 "$STATE" || rc=1
    fi
    $B sync
    if test "$mounted" = 1; then $B mount -o remount,ro /system || rc=1; fi
    exit "$rc"
}}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
test ! -e "$STATE"
test -d "$BACKUP"
test ! -e /system/vendor/unknown321
test ! -e /init.wampy.rc
test ! -e /init.remix.rc
test -f /{APPCFG}
test "$($B sha256sum /{APPCFG} | $B cut -d " " -f1)" = {appcfg_sha}
test -f "$BACKUP/appcfg"
test "$($B sha256sum "$BACKUP/appcfg" | $B cut -d " " -f1)" = {appcfg_sha}
test -f "$BACKUP/boot-before.img"
test "$($B sha256sum "$BACKUP/boot-before.img" | $B cut -d " " -f1)" = {boot_before_sha}
test "$($B sha256sum "$BOOTDEV" | $B cut -d " " -f1)" = {boot_before_sha}
test -f "$STAGE/boot-new.img"
test "$($B sha256sum "$STAGE/boot-new.img" | $B cut -d " " -f1)" = {boot_new_sha}
cd "$STAGE"
$B sha256sum -c payload.sha256
$B mkdir -m 700 "$STATE"
$B mount -o remount,rw /system
mounted=1
changed=1
{roots}{system}{checks}$B sed 's|^command: HgrmMediaPlayerApp$|command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh|' "$BACKUP/appcfg" > /{APPCFG}.remix-new
$B chmod 644 /{APPCFG}.remix-new
$B mv /{APPCFG}.remix-new /{APPCFG}
test "$($B grep -c '^command: /system/vendor/rockbox-zx300/hgrm-bridge-launch.sh$' /{APPCFG})" = 1
$B mkdir -p /data/rockbox-zx300/network
$B chmod 700 /data/rockbox-zx300 /data/rockbox-zx300/network
$B dd if=/dev/urandom of=/data/rockbox-zx300/network/random-seed bs=64 count=1
$B chmod 600 /data/rockbox-zx300/network/random-seed
$B touch /data/rockbox-zx300/enabled
boot_written=1
if ! $B dd if="$STAGE/boot-new.img" of="$BOOTDEV" bs=1048576; then
    exit 1
fi
$B sync
test "$($B head -c {boot_new_size} "$BOOTDEV" | $B sha256sum | $B cut -d " " -f1)" = {boot_new_sha}
$B cp -p "$STAGE/receipt.json" "$STATE/receipt.json"
$B sync
$B mount -o remount,ro /system
mounted=0
$B touch "$STATE/complete"
success=1
$B sync
echo ZXREMIX_DIRECT_INSTALL_COMPLETE_REBOOT_REQUIRED
'''


def install(d, bundle, backup_dir, apply, storage_ready, idle, space):
    m = inspect(bundle)
    model = check(d)
    storage_ready(d)
    space(d, m)
    if not apply:
        print('Dry run passed: Wampy-free Walkman One first-install payload; no writes.')
        return
    idle(d)
    backup_dir = Path(backup_dir).expanduser().resolve()
    require(not backup_dir.exists(), 'Use a new host backup directory')
    backup_dir.mkdir(parents=True, mode=0o700)
    tag = time.strftime('%Y%m%d-%H%M%S', time.gmtime()) + '-' + os.urandom(4).hex()
    stage = '/contents/.zx300-remix-direct-stage-' + tag
    remote_backup = BACKUP_ROOT + '/' + tag
    d.shell(B + ' mkdir -p ' + shlex.quote(stage) + ' ' + shlex.quote(remote_backup) +
            ' && ' + B + ' chmod 700 ' + shlex.quote(stage) + ' ' + shlex.quote(remote_backup))
    free = int(d.shell(B + ' df -k /contents | ' + B + " awk 'END{print $4}'")) * 1024
    require(free > 128 * 1024 * 1024,
            'Internal storage needs 128 MiB free for the direct-install backup')
    bootdev = _boot_device(d)
    d.shell(B + ' dd if=' + shlex.quote(bootdev) + ' of=' +
            shlex.quote(remote_backup + '/boot-before.img') + ' bs=1048576 && ' + B + ' sync')
    d.pull(remote_backup + '/boot-before.img', backup_dir / 'boot-before.img')
    before = (backup_dir / 'boot-before.img').read_bytes()
    boot_before_sha = hashlib.sha256(before).hexdigest()
    require(file_sha(backup_dir / 'boot-before.img') == boot_before_sha,
            'Host boot backup mismatch')
    require(d.shell(B + ' sha256sum ' + shlex.quote(remote_backup + '/boot-before.img')).split()[0]
            == boot_before_sha, 'Device boot backup differs from host backup')
    d.pull('/' + APPCFG, backup_dir / 'appcfg')
    appcfg_sha = file_sha(backup_dir / 'appcfg')
    require(d.shell(B + ' sha256sum /' + APPCFG).split()[0] == appcfg_sha,
            'Original appcfg backup hash mismatch')
    d.shell(B + ' cp -p /' + APPCFG + ' ' + shlex.quote(remote_backup + '/appcfg') +
            ' && ' + B + ' sync')
    require(d.shell(B + ' sha256sum ' + shlex.quote(remote_backup + '/appcfg')).split()[0]
            == appcfg_sha, 'Device appcfg backup hash mismatch')
    rbi = _boot_tool()
    init_remix = (SRC / 'resources/boot/init.remix.rc').read_bytes()
    patched = rbi.patch_direct_boot_image(before, init_remix)
    require(len(patched) <= len(before), 'New boot image exceeds the boot partition size')
    (backup_dir / 'boot-new.img').write_bytes(patched)
    boot_new_sha = hashlib.sha256(patched).hexdigest()
    receipt = {
        'schema': 1,
        'bootstrap': 'walkman-one-adb',
        'transaction': tag,
        'model_id': model,
        'device_sha256': hashlib.sha256(d.prefix[-1].encode()).hexdigest(),
        'bundle_sha256': file_sha(bundle),
        'backup': remote_backup,
        'boot_device': bootdev,
        'boot_before_sha256': boot_before_sha,
        'boot_new_sha256': boot_new_sha,
        'boot_new_size': len(patched),
        'appcfg_sha256': appcfg_sha,
    }
    (backup_dir / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        tarpath = tmp / 'stage.tar.gz'
        _stage_tar(bundle, m, receipt, tarpath)
        tx = tmp / 'transaction.sh'
        tx.write_text(script(stage, remote_backup, m, bootdev, boot_new_sha,
                             len(patched), boot_before_sha, appcfg_sha, model),
                      encoding='utf-8', newline='\n')
        d.push(tarpath, stage + '/stage.tar.gz')
        d.push(tx, stage + '/transaction.sh')
        d.push(backup_dir / 'boot-new.img', stage + '/boot-new.img')
        expected = file_sha(tarpath)
        txhash = file_sha(tx)
        d.shell('test "$(' + B + ' sha256sum ' + stage + '/stage.tar.gz | ' +
                B + ' cut -d " " -f1)" = ' + expected +
                ' && test "$(' + B + ' sha256sum ' + stage + '/transaction.sh | ' +
                B + ' cut -d " " -f1)" = ' + txhash +
                ' && ' + B + ' tar xzf ' + stage + '/stage.tar.gz -C ' + stage)
        print('Installing Wampy-free first-install payload; keep USB connected.', flush=True)
        result = d.shell(B + ' sh ' + stage + '/transaction.sh')
        require('ZXREMIX_DIRECT_INSTALL_COMPLETE_REBOOT_REQUIRED' in result,
                'No direct-install marker; keep the boot backup and stage for recovery')
    d.shell(B + ' rm -rf ' + shlex.quote(stage))
    print('Wampy-free first install complete. Backups retained on computer and player.')
    print('Reboot normally; the target boot image starts Remix init without Wampy.')


def _rollback_script(backup, bootdev, boot_before_sha, boot_new_sha, boot_new_size):
    return f'''#!/system/xbin/busybox sh
set -eu
B={B}
BACKUP={shlex.quote(backup)}
BOOTDEV={shlex.quote(bootdev)}
BOOT_BEFORE_SHA={boot_before_sha}
BOOT_NEW_SHA={boot_new_sha}
BOOT_NEW_SIZE={boot_new_size}
STATE={STATE}
test "$($B id -u)" = 0
$B grep -Eq '(^| )icx_pm_helper.icx_modelid=0x(2300000[467]|21000008)( |$)' /proc/cmdline
test -f "$STATE/complete"
test -f "$BACKUP/boot-before.img"
test "$($B sha256sum "$BACKUP/boot-before.img" | $B cut -d " " -f1)" = $BOOT_BEFORE_SHA
test "$($B head -c $BOOT_NEW_SIZE "$BOOTDEV" | $B sha256sum | $B cut -d " " -f1)" = $BOOT_NEW_SHA
if ! $B dd if="$BACKUP/boot-before.img" of="$BOOTDEV" bs=1048576; then
    exit 1
fi
$B sync
$B mount -o remount,rw /system
$B cp -p "$BACKUP/appcfg" /{APPCFG}.remix-restore
$B chmod 644 /{APPCFG}.remix-restore
$B mv /{APPCFG}.remix-restore /{APPCFG}
for n in {' '.join(shlex.quote(n) for n in ROOTS + SYSTEM_FILES)}; do
    $B rm -rf "/$n"
done
$B rm -rf /data/rockbox-zx300 "$STATE"
$B sync
$B mount -o remount,ro /system
echo ZXREMIX_DIRECT_ROLLBACK_COMPLETE_REBOOT_REQUIRED
'''


def rollback(d, backup_dir, apply, storage_ready, idle):
    model = check(d, False)
    storage_ready(d)
    root = Path(backup_dir).expanduser().resolve()
    receipt = json.loads((root / 'receipt.json').read_text())
    require(receipt.get('bootstrap') == 'walkman-one-adb', 'Not a direct-install backup')
    require(receipt.get('model_id') == model and
            receipt.get('device_sha256') == hashlib.sha256(d.prefix[-1].encode()).hexdigest(),
            'Backup belongs to another device')
    tag = receipt.get('transaction')
    require(re.fullmatch(r'[0-9]{8}-[0-9]{6}-[0-9a-f]{8}', tag or '') is not None,
            'Bad transaction ID')
    remote = receipt.get('backup')
    require(remote == BACKUP_ROOT + '/' + tag, 'Bad backup path')
    require(file_sha(root / 'boot-before.img') == receipt['boot_before_sha256'],
            'Host boot backup corrupted')
    require(file_sha(root / 'appcfg') == receipt['appcfg_sha256'],
            'Host appcfg backup corrupted')
    d.shell('test -f ' + STATE + '/receipt.json')
    d.shell('test -f ' + DIRECT_MARKER)
    require(d.shell(B + ' sha256sum ' + shlex.quote(remote + '/boot-before.img')).split()[0]
            == receipt['boot_before_sha256'], 'Device boot backup differs from host')
    require(d.shell(B + ' sha256sum ' + shlex.quote(remote + '/appcfg')).split()[0]
            == receipt['appcfg_sha256'], 'Device appcfg backup differs from host')
    if not apply:
        print('Direct-install rollback preflight passed. No writes.')
        return
    idle(d)
    stage = '/contents/.zx300-remix-direct-rollback-' + os.urandom(8).hex()
    d.shell(B + ' mkdir -m 700 ' + shlex.quote(stage))
    with tempfile.TemporaryDirectory() as tmp:
        tx = Path(tmp) / 'rollback.sh'
        tx.write_text(_rollback_script(remote, receipt['boot_device'],
                                       receipt['boot_before_sha256'],
                                       receipt['boot_new_sha256'],
                                       receipt['boot_new_size']),
                      encoding='utf-8', newline='\n')
        d.push(tx, stage + '/rollback.sh')
        d.shell('test "$(' + B + ' sha256sum ' + shlex.quote(stage + '/rollback.sh') +
                ' | ' + B + ' cut -d " " -f1)" = ' + file_sha(tx))
        result = d.shell(B + ' sh ' + shlex.quote(stage + '/rollback.sh'))
        require('ZXREMIX_DIRECT_ROLLBACK_COMPLETE_REBOOT_REQUIRED' in result,
                'Direct-install rollback incomplete; keep the boot backup')
    d.shell(B + ' rm -rf ' + shlex.quote(stage))
    print('Wampy-free Remix removed; original Walkman One boot and appcfg restored.')


def verify(d):
    check(d, False)
    d.shell('test -f ' + DIRECT_MARKER)
    d.shell('test -s /tmp/zx300-launcher.pid || exit 1; read p < /tmp/zx300-launcher.pid; '
            'case "$p" in ' + "''|*[!0-9]*) exit 1;; esac; kill -0 \"$p\" || exit 1")
    d.shell(B + ' grep -l libzx300_display_r7.so /proc/[0-9]*/maps >/dev/null')
    print('Post-reboot: direct-install marker, launcher and Sony display library present.')
