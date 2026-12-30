/* SPDX-License-Identifier: MIT */
#ifndef ZX300_HOTKEY_H
#define ZX300_HOTKEY_H
#include <stdbool.h>
#include <stdint.h>
struct hotkey {
    bool up, down, hold, pending;
    unsigned step;
    uint64_t first, last, cooldown;
};
static inline void hotkey_event(struct hotkey *h, unsigned code, int value, uint64_t ms)
{
    if (code == 35) {
        h->hold = value != 0;
        h->step = 0;
        h->pending = false;
        return;
    }
    if (code != 115 && code != 114) return;
    bool *key = code == 115 ? &h->up : &h->down;
    bool pressed = value != 0 && value != 2 && !*key;
    *key = value != 0;
    if (!pressed || h->hold || ms < h->cooldown) return;
    if (h->step && (ms - h->last > 1500 || ms - h->first > 4000)) h->step = 0;
    unsigned expected = h->step % 2 ? 114 : 115;
    if (code != expected) h->step = 0;
    if (!h->step && code != 115) return;
    if (!h->step) h->first = ms;
    h->last = ms;
    if (++h->step == 4) {
        h->step = 0;
        h->pending = true;
        h->cooldown = ms + 5000;
    }
}
static inline bool hotkey_tick(struct hotkey *h, uint64_t ms)
{
    (void)ms;
    bool fire = h->pending;
    h->pending = false;
    return fire;
}
#endif
