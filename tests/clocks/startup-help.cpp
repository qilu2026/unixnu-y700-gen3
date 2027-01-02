// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host tests for the BOE CN .184 startup policy in startup-help.h.
#include "startup-help.h"

int main() {
    for (unsigned mask = 0; mask < 256; ++mask) {
        TbStartupHelp h = {};
        const unsigned high = mask & 2 ? (mask & 64 ? 6 : 5) : 4;
        const unsigned cap = mask & 16 ? (mask & 128 ? 1152000 : 960000) : 1459200;
        for (unsigned i = 0; i < 1000; ++i) {
            const bool on = h.step(mask & 1 ? 250+i : 249, high, mask & 4 ? 42 : 41,
                                   mask & 8 ? 560 : 561, cap, mask & 32);
            // Ten qualifying looks including the first active one, then a bounded run and cooldown.
            const bool expected = (mask & 63) == 63 && i % 310 >= 9 && i % 310 < 209;
            if (on != expected) return 10;
        }
    }
    struct Stop { unsigned turn, known; int hot; unsigned cap; bool eligible; };
    const Stop stops[] = {
        {3300,44,530,1152000,true}, {320,41,530,1152000,true}, {320,44,580,1152000,true},
        {320,44,0,1152000,true}, {320,44,650,1152000,true}, {320,44,530,1459200,true},
        {320,44,530,1152000,false}
    };
    for (const auto &s : stops) {
        TbStartupHelp h = {};
        for (unsigned i = 0; i < 10; ++i) h.step(300+i,6,44,530,1152000,true);
        if (!h.active) return 11;
        if (h.step(s.turn,6,s.known,s.hot,s.cap,s.eligible) || !h.pause || h.active) return 12;
    }
    TbStartupHelp h = {};
    for (unsigned i = 0; i < 9; ++i) h.step(300+i,6,44,530,1152000,true);
    if (h.step(309,4,44,530,1152000,true) || h.streak) return 13;
    for (unsigned i = 0; i < 10; ++i) h.step(310+i,5,44,530,1152000,true);
    for (unsigned i = 0; i < 9; ++i)
        if (!h.step(320+i,3,44,579,1152000,true)) return 14;
    if (h.step(329,3,44,579,1152000,true) || !h.pause || h.active) return 15;
    return 0;
}
