// SPDX-License-Identifier: MIT
//! Separate from audio pressure: allow playback even when no new images fit.
//! Only the UI service owns the previous level and schedules a collection.
const MIB: i32 = 1024;

#[repr(C)]
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct Budget {
    pub level: u32,
    pub radius: u32,
    pub row_px: u32,
    pub player_px: u32,
    pub spacing_ms: u32,
}

fn budget(level: u32) -> Budget {
    match level {
        0 => Budget { level: 0, radius: 3, row_px: 96, player_px: 240, spacing_ms: 68 },
        1 => Budget { level: 1, radius: 1, row_px: 80, player_px: 240, spacing_ms: 120 },
        _ => Budget { level: 2, radius: 0, row_px: 0, player_px: 0, spacing_ms: 180 },
    }
}

// Match the C-only analyzer's pressure thresholds exactly: stop at 22 MiB
// (32 MiB when already stopped), reduce at 36 MiB (46 MiB when already
// reduced). RSS is intentionally not an earlier trigger; QML keeps the
// online player at 360px at level 0 and 240px at level 1, as it did for the
// C-only pressure field. A missing sample keeps the previous level, matching
// az_pressure() instead of forcing covers off.
#[no_mangle]
pub extern "C" fn zx_cover_budget(available_kib: i32, _rss_kib: u32, previous: u32) -> Budget {
    let previous = previous.min(2);
    if available_kib < 0 {
        return budget(previous);
    }
    let stop = if previous == 2 { 32 } else { 22 };
    let reduce = if previous == 0 { 36 } else { 46 };
    if available_kib < stop * MIB {
        return budget(2);
    }
    if available_kib < reduce * MIB {
        return budget(1);
    }
    budget(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn logged_crash_sample_drops_all_textures() {
        let avail = 18276 + (3372 - 216 - 304) * 3 / 4;
        let b = zx_cover_budget(avail, 226828, 0);
        assert_eq!((b.level, b.row_px, b.player_px), (2, 0, 0));
        assert_eq!(zx_cover_budget(-1, 0, 0).level, 0);
        assert_eq!(zx_cover_budget(39 * MIB, 211 * 1024, 1).level, 1);
        assert_eq!(zx_cover_budget(66 * MIB, 211 * 1024, 2).level, 0);
    }

    #[test]
    fn recovery_hysteresis_and_bounded_decode() {
        let mut previous = 0;
        for (avail, expected) in [(64,0),(41,0),(43,0),(25,1),(27,1),(37,1),(39,1),(50,0),(56,0)] {
            let b = zx_cover_budget(avail * MIB, 0, previous);
            assert_eq!(b.level, expected);
            previous = b.level;
            assert!(b.radius <= 3 && b.spacing_ms >= 68);
            assert!(7 * b.row_px * b.row_px * 4 <= 448 * 1024);
            assert!(b.player_px <= 240);
        }
        assert_eq!(zx_cover_budget(20 * MIB, 0, 2).level, 2);
        assert_eq!(zx_cover_budget(33 * MIB, 0, 2).level, 1);
        assert_eq!(zx_cover_budget(47 * MIB, 0, 2).level, 0);
        assert_eq!(zx_cover_budget(36 * MIB, 0, 0).level, 0);
    }

    #[test]
    fn rss_does_not_lower_the_c_only_thresholds() {
        assert_eq!(zx_cover_budget(80 * MIB, 185 * 1024, 0).level, 0);
        assert_eq!(zx_cover_budget(80 * MIB, 170 * 1024, 1).level, 0);
        assert_eq!(zx_cover_budget(80 * MIB, 160 * 1024, 1).level, 0);
        assert_eq!(zx_cover_budget(-1, 226828, 2).level, 2);
        assert_eq!(zx_cover_budget(-1, 226828, 1).level, 1);
    }
}
