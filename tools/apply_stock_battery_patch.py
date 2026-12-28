#!/usr/bin/env python3
"""Build a stock-UI battery-percentage player for NW-ZX300 Walkman One.

Only two embedded QML resources are changed:
  * BatteryRemainingImageIcon.qml: keep the native battery image and overlay
    a black/white percentage badge; read capacity from battery sysfs.
  * StatusBar.qml: route native battery images to that percentage component.
No Patchman topbar, external QML files, or other UI changes are involved.

Target stock player SHA-256:
  f515f75e48e84460c18707e5408c6c09c26a77a13deccdee23e220dc81f49124
"""
import argparse
import hashlib
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
RES = ROOT / "resources" / "stock-battery"
STOCK_SHA = "f515f75e48e84460c18707e5408c6c09c26a77a13deccdee23e220dc81f49124"

# Resource locations in the stock player.
STATUS_OFF = 0x5E7B36
STATUS_SLOT = 2448
STATUS_STOCK_LEN = 2444
BATTERY_HEADER = 0x6101C0
BATTERY_LEN = 2712


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def apply_battery_resources(data: bytearray) -> bool:
    """Apply the embedded QML battery resources in place.

    Returns True when the resources were written, False when the same
    patched resources were already present. Raises SystemExit if the
    resource layout is not one of the two supported states.
    """
    status_qml = (RES / "StatusBar.qml").read_bytes()
    battery_qml = (RES / "BatteryRemainingImageIcon.qml").read_bytes()
    if len(status_qml) > STATUS_SLOT - 4:
        raise SystemExit("StatusBar.qml exceeds its resource slot")
    if len(battery_qml) > BATTERY_LEN:
        raise SystemExit("BatteryRemainingImageIcon.qml exceeds its resource slot")
    status_len = int.from_bytes(data[STATUS_OFF:STATUS_OFF + 4], "big")
    battery_len = int.from_bytes(data[BATTERY_HEADER:BATTERY_HEADER + 4], "big")
    if battery_len != BATTERY_LEN:
        raise SystemExit("Unexpected battery resource length")
    if status_len == len(status_qml):
        if bytes(data[STATUS_OFF + 4:STATUS_OFF + 4 + len(status_qml)]) != status_qml:
            raise SystemExit("StatusBar resource length matches but content differs")
        if bytes(data[BATTERY_HEADER + 4:BATTERY_HEADER + 4 + len(battery_qml)]) == battery_qml:
            return False
        # Older patched players carried an earlier BatteryRemainingImageIcon.qml.
        # Keep the fixed 2712-byte slot and replace it with the current resource.
        data[BATTERY_HEADER:BATTERY_HEADER + 4] = BATTERY_LEN.to_bytes(4, "big")
        data[BATTERY_HEADER + 4:BATTERY_HEADER + 4 + BATTERY_LEN] = (
            battery_qml + b" " * (BATTERY_LEN - len(battery_qml))
        )
        return True
    if status_len != STATUS_STOCK_LEN:
        raise SystemExit("Unexpected stock StatusBar resource length")
    data[STATUS_OFF:STATUS_OFF + STATUS_SLOT] = (
        len(status_qml).to_bytes(4, "big")
        + status_qml
        + b"\0" * (STATUS_SLOT - 4 - len(status_qml))
    )
    data[BATTERY_HEADER:BATTERY_HEADER + 4] = BATTERY_LEN.to_bytes(4, "big")
    data[BATTERY_HEADER + 4:BATTERY_HEADER + 4 + BATTERY_LEN] = (
        battery_qml + b" " * (BATTERY_LEN - len(battery_qml))
    )
    return True


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("original", type=pathlib.Path)
    ap.add_argument("output", type=pathlib.Path)
    args = ap.parse_args()

    original = args.original.resolve()
    output = args.output.resolve()
    if original == output:
        raise SystemExit("Input and output must differ")

    data = bytearray(original.read_bytes())
    if sha256(data) != STOCK_SHA:
        raise SystemExit("Unsupported stock player SHA-256")
    apply_battery_resources(data)

    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    print(sha256(bytes(data)))


if __name__ == "__main__":
    main()
