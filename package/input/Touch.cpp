// Copyright (c) 2026, UniXNU contributors. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause-Patent
// The touch screen of the TB321FU, off without tb321fu-touch=<n>:
//   1  read the clock branches and the pins; nothing is written
//   2  vote for the bus clocks, set the four bus pins, read the bus engine's identity
//   3  start the engine, send it its own data back, read the touch chip's identity
//   4  load the chip's firmware into its memory and hand the first finger to the pointer
// The first refusal ends it. The board's facts: SPI on gpio 48 to 51 (qup1_se4), interrupt line gpio 162, 9.6 MHz, stream
// 0xa3 from the tablet's device tree; clock and pin registers from Linux 6.12 gcc-sm8650.c and pinctrl-sm8650.c.
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/thread.h>
#include <mach/mach_time.h>
#include <pexpert/pexpert.h>
#include "Input.h"
extern "C" {
#include "GeniSpi.h"
#include "SmmuBypass.h"
#include "TouchChip.h"
bool tb321fu_bl_screen_off(void);      // Tb321fuBacklight.cpp
bool tb321fu_buttons_proven(void);     // Tb321fuButtons.cpp
#if defined(TB321FU_TOUCH_ADDON)
uint8_t *tb321fu_read_touch_image(void);
#else
extern const uint8_t native_touch_firmware[];
extern const uint32_t native_touch_firmware_size;
#endif
extern volatile uint32_t tb321fu_tune[8];   // Display.cpp
IOLock *tb710fu_apps_smmu_lock(void);
}

namespace {
constexpr uint64_t kGcc = 0x100000, kTlmm = 0xf100000, kEngine = 0xa90000, kWrapper = 0xac0000, kSmmu = 0x15000000;
constexpr uint32_t kSmmuBytes = 0xd0000, kStream = 0xa3;
constexpr uint32_t kVote = 0x52008, kPllVote = 0x52020, kPllMode = 0x0;
constexpr uint32_t kVotes = 1u << 18 | 1u << 19 | 1u << 20 | 1u << 21 | 1u << 26;
constexpr uint32_t kMasterAhb = 0x2313c, kSlaveAhb = 0x23140, kCore = 0x23144, kCore2x = 0x23154, kSerial = 0x183bc;
constexpr uint32_t kRcg = 0x183c8, kRcgCfg = kRcg + 4, kRcgDfs = kRcg + 0x14;
constexpr uint32_t kOff = 1u << 31, kGated = 1u << 1;
constexpr unsigned kFirstPin = 48, kPins = 4, kIrqPin = 162, kLevels = 8;
constexpr uint32_t kPinBus = 1u | 1u << 2 | 2u << 6;   // pull down, function 1 (qup1_se4), 6 mA
constexpr unsigned kHz = 9600000, kPollMs = 8, kFollowMs = 1, kQuietMs = 2000, kReportMs = 300000;
constexpr uint32_t kPinWatch = 1u << 1 | 1u << 2 | 1u << 4;   // rising edge, kept in the status word; no interrupt is sent
constexpr uint64_t kReloadPause = 60ull * 1000 * 1000 * 1000;
constexpr size_t kDma = 64 * 1024;

struct Window {
    IOMemoryMap *map;
    uintptr_t va;
};

// Plain loads and stores: the hypervisor that emulates the SMMU's registers cannot follow one with a writeback.
uint32_t load(uintptr_t at)
{
    uint32_t value;
    __asm__ volatile("ldr %w0, [%1]\n\tdsb ld" : "=r"(value) : "r"(at) : "memory");
    return value;
}
void store(uintptr_t at, uint32_t value)
{
    __asm__ volatile("str %w0, [%1]\n\tdsb sy" : : "r"(value), "r"(at) : "memory");
}
uint32_t busLoad(void *base, uint32_t reg)
{
    return load(reinterpret_cast<uintptr_t>(base) + reg);
}
void busStore(void *base, uint32_t reg, uint32_t value)
{
    store(reinterpret_cast<uintptr_t>(base) + reg, value);
}
uint32_t smmuLoad(void *base, unsigned reg)
{
    return busLoad(base, reg);
}
void smmuStore(void *base, unsigned reg, uint32_t value)
{
    busStore(base, reg, value);
}
void spin(void *, unsigned us)
{
    uint64_t rate, start, now;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(rate));
    __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(start));
    do {
        __asm__ volatile("isb\n\tmrs %0, cntvct_el0" : "=r"(now));
    } while (now - start < rate * us / 1000000 + 1);
}
void sleepMs(void *, unsigned ms)
{
    IOSleep(ms);
}

// The chip counts from the upright panel's top left. macOS turns pointer places itself when the picture is turned.
void place(int x, int y, uint32_t *px, uint32_t *py)
{
    *px = static_cast<uint32_t>(x) * 0x7fff / CHIP_X_MAX;
    *py = static_cast<uint32_t>(y) * 0x7fff / CHIP_Y_MAX;
}

bool open(Window &w, uint64_t at, uint64_t bytes)
{
    IODeviceMemory *memory = IODeviceMemory::withRange(at, bytes);
    w.map = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    OSSafeReleaseNULL(memory);
    w.va = w.map ? static_cast<uintptr_t>(w.map->getVirtualAddress()) : 0;
    return w.va != 0;
}

enum Cache {Clean, Flush, Drop};
void cache(void *p, size_t bytes, Cache how)
{
    uint64_t type;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(type));
    const uintptr_t line = 4u << (type >> 16 & 15), end = reinterpret_cast<uintptr_t>(p) + bytes;
    for (uintptr_t at = reinterpret_cast<uintptr_t>(p) & ~(line - 1); at < end; at += line) {
        if (how == Clean) {
            __asm__ volatile("dc cvac, %0" : : "r"(at) : "memory");
        } else {
            __asm__ volatile("dc civac, %0" : : "r"(at) : "memory");
        }
    }
    __asm__ volatile("dsb sy" : : : "memory");
}
void cleanCache(void *, void *p, size_t bytes)
{
    cache(p, bytes, Clean);
}
void flushCache(void *, void *p, size_t bytes)
{
    cache(p, bytes, Flush);
}
void dropCache(void *, void *p, size_t bytes)
{
    cache(p, bytes, Drop);
}

struct Touch {
    Window low, serial, branches, votes, pins, irq, engine, wrapper, smmu;
    struct geni_spi spi;
    struct nvt_bus bus;
    struct nvt_chip chip;
    struct nvt_fw firmware;
    IOBufferMemoryDescriptor *dma;
    uint8_t *tx, *rx;
    int busError;
    uint32_t busBytes;
};

int transfer(void *context, const uint8_t *tx, uint8_t *rx, size_t bytes)
{
    Touch *t = static_cast<Touch *>(context);
    const int r = geni_spi_transfer(&t->spi, tx, rx, bytes, 0);
    if (r && !t->busError) {
        t->busError = r;
        t->busBytes = static_cast<uint32_t>(bytes);
        printf("tb321fu touch: bus error %d, %u bytes, irq %08x status %08x fifo %08x %08x dma %x %x in %u %u\n", r,
               t->busBytes, t->spi.snap_irq, t->spi.snap_status, t->spi.snap_txfs, t->spi.snap_rxfs, t->spi.snap_dma_tx,
               t->spi.snap_dma_rx, t->spi.snap_dma_txin, t->spi.snap_dma_rxin);
    }
    return r;
}

uint32_t branch(const Touch &t, uint32_t reg)
{
    return load(t.branches.va + (reg & 0xfff));
}

void readClocks(const Touch &t, const char *when)
{
    printf("tb321fu touch: %s, vote %08x pll %08x, ahb %08x %08x core %08x %08x serial %08x, source %08x levels %08x\n", when,
           load(t.votes.va + (kVote & 0xfff)), load(t.low.va + kPllMode), branch(t, kMasterAhb), branch(t, kSlaveAhb),
           branch(t, kCore), branch(t, kCore2x), load(t.serial.va + (kSerial & 0xfff)),
           load(t.serial.va + (kRcgCfg & 0xfff)), load(t.serial.va + (kRcgDfs & 0xfff)));
    printf("tb321fu touch: %s, pins %08x %08x %08x %08x, interrupt pin %08x level %08x\n", when, load(t.pins.va),
           load(t.pins.va + 0x1000), load(t.pins.va + 0x2000), load(t.pins.va + 0x3000), load(t.irq.va),
           load(t.irq.va + 4));
}

bool observe(Touch &t)
{
    if (!open(t.low, kGcc, 0x1000) || !open(t.serial, kGcc + 0x18000, 0x1000) || !open(t.branches, kGcc + 0x23000, 0x1000) ||
        !open(t.votes, kGcc + 0x52000, 0x1000) || !open(t.pins, kTlmm + kFirstPin * 0x1000, kPins * 0x1000) ||
        !open(t.irq, kTlmm + kIrqPin * 0x1000, 0x1000)) {
        printf("tb321fu touch: refused (map)\n");
        return false;
    }
    readClocks(t, "found");
    return true;
}

bool power(Touch &t)
{
    const uintptr_t pll = t.votes.va + (kPllVote & 0xfff), vote = t.votes.va + (kVote & 0xfff);
    store(pll, load(pll) | 1u);
    store(vote, load(vote) | kVotes);
    bool on = false;
    for (unsigned i = 0; i < 2000 && !on; ++i) {
        // A branch under hardware gating shows off while nothing uses it and wakes on an access.
        const uint32_t m = branch(t, kMasterAhb), s = branch(t, kSlaveAhb);
        on = (!(m & kOff) || (m & kGated)) && (!(s & kOff) || (s & kGated)) && !(branch(t, kCore) & kOff) &&
             !(branch(t, kCore2x) & kOff) && !(load(t.serial.va + (kSerial & 0xfff)) & kOff);
        if (!on) {
            spin(nullptr, 10);
        }
    }
    if (on) {
        for (unsigned i = 0; i < kPins; ++i) {
            store(t.pins.va + i * 0x1000, kPinBus);
        }
    }
    readClocks(t, on ? "on" : "refused (clocks)");
    if (!on || !open(t.wrapper, kWrapper, 0x2000) || !open(t.engine, kEngine, 0x4000)) {
        return false;
    }
    t.spi.se = {reinterpret_cast<void *>(t.engine.va), busLoad, busStore, spin};
    t.spi.wrapper = {reinterpret_cast<void *>(t.wrapper.va), busLoad, busStore, spin};
    printf("tb321fu touch: reading the bus engine\n");
    const int r = geni_spi_read_info(&t.spi);
    const struct geni_spi_info &i = t.spi.info;
    printf("tb321fu touch: engine %d, wrapper %08x firmware %08x protocol %u, fifo off %d (%08x) depth %u width %u, status %08x\n",
           r, i.qup_hw_version, i.fw_revision, i.protocol, i.fifo_disabled, i.if_disable, i.tx_fifo_depth, i.fifo_width_bits,
           i.geni_status);
    return !r && i.protocol == GENI_PROTO_SPI;
}

bool memory(Touch &t)
{
    t.dma = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
        kernel_task, static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous),
        2 * kDma, 0xfffffff000ULL);
    if (!t.dma || t.dma->prepare() != kIOReturnSuccess || !open(t.smmu, kSmmu, kSmmuBytes)) {
        printf("tb321fu touch: refused (memory)\n");
        return false;
    }
    addr64_t bytes = 0;
    const uint64_t at = t.dma->getPhysicalSegment(0, &bytes);
    uint8_t *va = static_cast<uint8_t *>(t.dma->getBytesNoCopy());
    if (!va || !at || bytes < 2 * kDma) {
        printf("tb321fu touch: refused (segment)\n");
        return false;
    }
    bzero(va, 2 * kDma);
    cache(va, 2 * kDma, Flush);
    struct smmu_io io = {reinterpret_cast<void *>(t.smmu.va), smmuLoad, smmuStore};
    // Held from the search for a free stream entry to its write; the Wi-Fi driver takes an entry the same way.
    IOLock *lock = tb710fu_apps_smmu_lock();
    if (!lock) {
        printf("tb321fu touch: refused (lock)\n");
        return false;
    }
    IOLockLock(lock);
    struct smmu_plan plan = smmu_plan_bypass(&io, kStream, at, 2 * kDma);
    printf("tb321fu touch: stream %x, group %u bank %u, shared %d ready %d, %s\n", kStream, plan.slot, plan.bank, plan.reuse,
           plan.bank_ready, plan.error ? plan.error : "planned");
    // The USB console already runs through this pass-through bank. Only join it; never set it up here.
    if (plan.error || !plan.bank_ready) {
        IOLockUnlock(lock);
        return false;
    }
    const char *error = smmu_configure_bypass(&io, &plan, kStream);
    IOLockUnlock(lock);
    if (error) {
        printf("tb321fu touch: refused (%s)\n", error);
        return false;
    }
    t.spi.use_dma = 1;
    t.spi.dma = {nullptr, cleanCache, flushCache, dropCache, va, va + kDma, at, at + kDma, kDma};
    return true;
}

uint64_t sourceHz(uint32_t cfg, uint32_t m, uint32_t n)
{
    const unsigned source = cfg >> 8 & 7, half = cfg & 0x1f;
    uint64_t hz = source == 0 ? 19200000 : source == 1 ? 600000000 : source == 6 ? 300000000 : 0;
    if (half) {
        hz = hz * 2 / (half + 1);
    }
    if (cfg >> 12 & 3) {
        const uint32_t over = m & 0xffff, under = (~n & 0xffff) + over;
        hz = under ? hz * over / under : 0;
    }
    return hz;
}

bool start(Touch &t)
{
    const uintptr_t rcg = t.serial.va + (kRcg & 0xfff);
    if (t.spi.info.fifo_disabled && !memory(t)) {
        return false;
    }
    t.spi.poll_limit = 400000;
    t.spi.poll_only = 2;
    int r = geni_spi_init(&t.spi);
    if (r) {
        printf("tb321fu touch: refused (engine start %d)\n", r);
        return false;
    }
    // With frequency levels on, the engine picks one of eight; otherwise the source has the one rate it is set to.
    uint64_t best = 0, clock = 0;
    unsigned level = 0;
    const bool levels = load(rcg + 0x14) & 1;
    for (unsigned i = 0; i < (levels ? kLevels : 1); ++i) {
        const uint64_t hz = levels ? sourceHz(load(rcg + 0x1c + 4 * i), load(rcg + 0x5c + 4 * i), load(rcg + 0x9c + 4 * i))
                                   : sourceHz(load(rcg + 4), load(rcg + 8), load(rcg + 12));
        const uint64_t bus = hz ? hz / ((hz + kHz - 1) / kHz * t.spi.oversampling) : 0;
        if (bus > best) {
            best = bus;
            clock = hz;
            level = i;
        }
    }
    r = best ? geni_spi_set_clock(&t.spi, kHz, static_cast<unsigned>(clock), level) : -1;
    printf("tb321fu touch: levels %d, level %u of %llu Hz, bus %llu Hz, set %d\n", levels, level, clock, best, r);
    if (r) {
        return false;
    }
    uint8_t out[16], back[16] = {};
    for (unsigned i = 0; i < sizeof(out); ++i) {
        out[i] = static_cast<uint8_t>(0x11 * (i + 1));
    }
    geni_spi_setup(&t.spi, GENI_SPI_LOOP, 0);
    r = transfer(&t, out, back, sizeof(out));
    geni_spi_setup(&t.spi, 0, 0);
    printf("tb321fu touch: own data back %d, %s, %02x %02x %02x %02x\n", r, memcmp(out, back, sizeof(out)) ? "wrong" : "right",
           back[0], back[1], back[2], back[3]);
    if (r || memcmp(out, back, sizeof(out))) {
        return false;
    }
    t.tx = static_cast<uint8_t *>(IOMallocData(NVT_TRANSFER_LEN + 8));
    t.rx = static_cast<uint8_t *>(IOMallocData(NVT_READ_MAX + 2));
    if (!t.tx || !t.rx) {
        return false;
    }
    t.bus = {&t, transfer, sleepMs};
    t.chip.bus = &t.bus;
    t.chip.scratch = t.tx;
    t.chip.rxbuf = t.rx;
    r = chip_identify(&t.chip);
    const uint8_t *id = t.chip.id;
    printf("tb321fu touch: chip %d, identity %02x %02x %02x %02x %02x %02x\n", r, id[0], id[1], id[2], id[3], id[4], id[5]);
    return !r;
}

bool load(Touch &t)
{
    struct nvt_chip &c = t.chip;
    const int r = chip_download(&c, &t.firmware);
    printf("tb321fu touch: firmware %d, try %u step %u rc %d, copy %02x state %02x polls %u\n", r, c.dl_attempt, c.dl_stage,
           c.dl_rc, c.dl_wait_value, c.dl_reset_state[0], c.dl_polls);
    if (r) {
        if (!nvt_read_bld_crc(&c, &t.firmware)) {
            printf("tb321fu touch: checksums %02x, image %08x %08x given %08x %08x found %08x %08x\n", c.crc_flags,
                   c.crc_bin[0], c.crc_bin[1], c.crc_golden[0], c.crc_golden[1], c.crc_result[0], c.crc_result[1]);
        }
        return false;
    }
    struct nvt_fw_info info = {};
    const int known = nvt_get_fw_info(&c, &info);
    printf("tb321fu touch: firmware info %d, version %02x type %02x, %u by %u, up to %u %u, pid %04x\n", known, info.fw_ver,
           info.fw_type, info.x_num, info.y_num, info.abs_x_max, info.abs_y_max, info.pid);
    return true;
}

uint64_t nowNs()
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

// The chip raises its line when a report is ready. The pin keeps the edge until it is cleared here, before the read.
bool signalled(const Touch &t)
{
    if (!(load(t.irq.va + 0xc) & 1)) {
        return false;
    }
    store(t.irq.va + 0xc, 0);
    return true;
}

void follow(Touch &t)
{
    uint8_t report[CHIP_REPORT_BYTES];
    struct chip_finger fingers[CHIP_FINGERS];
    uint32_t reads = 0, good = 0, bad = 0, errors = 0, taps = 0, posts = 0, lost = 0, reloads = 0, dead = 0, burst = 0;
    uint32_t signals = 0, quiet = 0, waited = 0, missed = 0, strokes = 0;
    uint32_t apart[5] = {};      // a finger's reports by the time since the one before: up to 7, 9.5, 12, 18 ms and more
    uint64_t reloaded = 0, last = 0;
    int held = 0, x = 0, y = 0;
    bool pressed = false, always = false, onScreen = false;
    unsigned shownFingers = 0;
    store(t.irq.va + 8, (load(t.irq.va + 8) & ~0x1fu) | kPinWatch);
    store(t.irq.va + 0xc, 0);
    printf("tb321fu touch: waits for the chip's line, pin %08x status %08x\n", load(t.irq.va + 8), load(t.irq.va + 0xc));
    for (;;) {
        // The chip reports 120 times a second. Looked for every 8 ms, its reports arrive now one, now two rounds apart and a dragged window
        // stutters, so a finger on the screen is followed at every millisecond.
        const unsigned step = (held || shownFingers) && !always && !tb321fu_tune[5] ? kFollowMs : kPollMs;
        IOSleep(step);
        if ((waited += step) >= kReportMs) {
            waited = 0;
            printf("tb321fu touch: reports apart up to 7 ms %u, 9.5 ms %u, 12 ms %u, 18 ms %u, more %u\n", apart[0], apart[1], apart[2],
                   apart[3], apart[4]);
            printf("tb321fu touch: signals %u reads %u good %u bad %u errors %u, taps %u posts %u lost %u, reloads %u\n", signals,
                   reads, good, bad, errors, taps, posts, lost, reloads);
        }
        const bool signal = signalled(t);
        signals += signal;
        // Between signals the buffer is read only now and then, to notice a finger whose signal never came.
        if (!signal && !always && (quiet += step) < kQuietMs) {
            continue;
        }
        quiet = 0;
        unsigned count = 0;
        enum chip_report kind = CHIP_BAD;
        if (chip_read(&t.chip, report)) {
            t.busError = 0;
            if (++errors > 200) {
                break;
            }
        } else {
            kind = chip_decode(report, fingers, &count);
        }
        if (++reads <= 3 || (signal && signals <= 12)) {
            printf("tb321fu touch: read %u signal %u kind %d fingers %u, %02x %02x %02x %02x %02x %02x sum %02x\n", reads, signals,
                   kind, count, report[0], report[1], report[2], report[3], report[4], report[5], report[64]);
        }
        if (count && !signal && !held && !always && ++missed == 3) {
            always = true;
            printf("tb321fu touch: a finger without a signal, so the buffer is read all the time\n");
        }
        if (kind == CHIP_WATCHDOG) {
            if (shownFingers) {
                native_screen_post(nullptr, 0);
                shownFingers = 0;
            }
            // The chip's own watchdog stopped its firmware: load it again, at most five times without a minute between them.
            if (++dead > 3) {
                dead = 0;
                const uint64_t now = nowNs();
                burst = now - reloaded > kReloadPause ? 1 : burst + 1;
                reloaded = now;
                ++reloads;
                if (burst > 5 || !load(t)) {
                    break;
                }
                store(t.irq.va + 0xc, 0);
            }
            quiet = kQuietMs;
            continue;
        }
        dead = 0;
        if (kind == CHIP_BAD) {
            ++bad;
            continue;
        }
        ++good;
        if (count) {
            const uint64_t at = nowNs() / 1000, us = at - last;
            if (last && us < 100000) {
                ++apart[us <= 7000 ? 0 : us <= 9500 ? 1 : us <= 12000 ? 2 : us <= 18000 ? 3 : 4];
            }
            last = at;
        } else {
            if (last && ++strokes <= 60) {
                printf("tb321fu touch: stroke %u, reports apart up to 7 ms %u, 9.5 ms %u, 12 ms %u, 18 ms %u, more %u\n", strokes, apart[0],
                       apart[1], apart[2], apart[3], apart[4]);
            }
            last = 0;
        }
        // With the screen off a touch does nothing, as on any tablet, once the power button has shown that it can turn the screen on.
        if (tb321fu_bl_screen_off() && tb321fu_buttons_proven()) {
            if (shownFingers) {
                native_screen_post(nullptr, 0);
                shownFingers = 0;
            }
            if (!held) {
                continue;
            }
            count = 0;
        }
        // All fingers up is also the moment to change between the touch screen and the pointer.
        if (!onScreen && !held && native_screen_wanted()) {
            onScreen = true;
        } else if (onScreen && !count && !shownFingers && !native_screen_wanted()) {
            onScreen = false;
        }
        if (onScreen) {
            struct native_finger all[CHIP_FINGERS];
            for (unsigned i = 0; i < count; ++i) {
                all[i] = {fingers[i].id, fingers[i].x, fingers[i].y};
            }
            if (count || shownFingers) {
                native_screen_post(all, count) ? ++posts : ++lost;
            }
            if (count > shownFingers && ++taps <= 40) {
                printf("tb321fu touch: %u fingers, the first at %d %d\n", count, fingers[0].x, fingers[0].y);
            }
            shownFingers = count;
            continue;
        }
        const struct chip_finger *finger = nullptr;
        for (unsigned i = 0; i < count; ++i) {
            if (!held || fingers[i].id == held) {
                finger = &fingers[i];
                break;
            }
        }
        if (finger) {
            const bool first = !held, moved = first || finger->x != x || finger->y != y;
            held = finger->id;
            x = finger->x;
            y = finger->y;
            uint32_t px, py;
            place(x, y, &px, &py);
            if (first) {
                // The pointer arrives before it presses, so what is under it can notice.
                native_pointer_post(0, px, py) ? ++posts : ++lost;
                if (++taps <= 40) {
                    printf("tb321fu touch: finger %d of %u at %d %d\n", held, count, x, y);
                }
            } else if (moved || !pressed) {
                native_pointer_post(1, px, py) ? ++posts : ++lost;
                pressed = true;
            }
        } else if (held) {
            uint32_t px, py;
            place(x, y, &px, &py);
            if (!pressed) {
                native_pointer_post(1, px, py);
                IOSleep(20);
            }
            native_pointer_post(0, px, py) ? ++posts : ++lost;
            held = 0;
            pressed = false;
        }
    }
    if (held) {
        uint32_t px, py;
        place(x, y, &px, &py);
        native_pointer_post(0, px, py);
    }
    printf("tb321fu touch: stopped, reads %u good %u bad %u errors %u reloads %u\n", reads, good, bad, errors, reloads);
}

void run(void *, wait_result_t)
{
    unsigned stage = 0;
    PE_parse_boot_argn("tb321fu-touch", &stage, sizeof(stage));
    thread_set_thread_name(current_thread(), "tb321fu-touch");
    // After storage and USB have their routes and the log is up.
    IOSleep(20000);
#if defined(TB321FU_TOUCH_ADDON)
    constexpr uint32_t native_touch_firmware_size = 196608;
    uint8_t *native_touch_firmware = stage >= 4 ? tb321fu_read_touch_image() : nullptr;
    if (stage >= 4 && !native_touch_firmware) {
        printf("tb321fu touch: missing or invalid local firmware, leaving touch off\n");
        thread_terminate(current_thread());
        __builtin_unreachable();
    }
#endif
    Touch *t = IOMallocType(Touch);
    bool ok = observe(*t);
    if (ok && stage >= 2) {
        ok = power(*t);
    }
    if (ok && stage >= 3) {
        ok = start(*t);
    }
    if (ok && stage >= 4) {
        ok = !chip_firmware(&t->firmware, native_touch_firmware, native_touch_firmware_size);
        printf("tb321fu touch: firmware image %s, %u parts, code %x data %x\n", ok ? "read" : "refused", t->firmware.count,
               t->firmware.part[0].size, t->firmware.part[1].size);
        ok = ok && load(*t);
    }
    printf("tb321fu touch: stage %u %s\n", stage, ok ? "passed" : "refused");
    if (ok && stage >= 4) {
        follow(*t);
    }
#if defined(TB321FU_TOUCH_ADDON)
    if (native_touch_firmware) {
        IOFreeData(native_touch_firmware, native_touch_firmware_size);
    }
#endif
    thread_terminate(current_thread());
    __builtin_unreachable();
}
}

extern "C" void native_tb321fu_touch_start(void)
{
    unsigned stage = 0;
    thread_t thread = nullptr;
    if (!PE_parse_boot_argn("tb321fu-touch", &stage, sizeof(stage)) || !stage) {
        return;
    }
    if (kernel_thread_start(run, nullptr, &thread) == KERN_SUCCESS) {
        thread_deallocate(thread);
    }
}
