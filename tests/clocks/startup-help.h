// SPDX-License-Identifier: BSD-2-Clause-Patent
// Source: the BOE CN .184 startup experiment described in docs/boe184-startup.md.
#pragma once

// Only the speed thread owns this state. No changes to CPU clocks or thermal limits.
struct TbStartupHelp {
    unsigned streak, quiet, active, pause;
    bool step(unsigned turn, unsigned high, unsigned known, int hot, unsigned cap, bool ok) {
        const bool allowed = ok && turn >= 250 && turn < 3300 &&
            known >= 42 && hot > 0 && hot < 580 && (cap == 960000u || cap == 1152000u);
        if (active) {
            quiet = high < 4 ? quiet + 1 : 0;
            if (allowed && quiet < 10 && active < 200) {
                ++active;
                return true;
            }
            active = quiet = streak = 0;
            pause = 100;
        } else if (pause) {
            --pause;
        } else if (allowed && high >= 5 && hot <= 560) {
            if (++streak >= 10) {
                streak = 0;
                active = 1;
                return true;
            }
        } else {
            streak = 0;
        }
        return false;
    }
};
