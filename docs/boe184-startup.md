<!-- SPDX-License-Identifier: BSD-2-Clause-Patent -->
# Temporary use of the small cores at startup

On 2027-01-02 a 12 GB BOE TB321FU running a local CN .184 dual-boot profile showed a long busy interval after login. With ordinary work restricted to cores 2–7, the busiest core of each fast cluster reported 100% at all 12 samples after the first login. The busiest small core reported zero. The local thermal controller had limited the fast clusters to at most 960 MHz during those samples.

## What ran

`tests/clocks/startup-help.h` contains the decision function from the second kernel. Both builds used the same local clock limits, 120 Hz direct scanout, graphics bundle, touch policy, Wi-Fi and Bluetooth. The second build let the scheduler use all eight cores briefly. The compositor stayed bound to core 7. The scheduler could place any ordinary work on the small cores.

The display speed thread kept one zero-initialized `TbStartupHelp` and called `step` after each roughly 100 ms look. The arguments were the loop count, the number of cores 2–7 at least 80% busy, the count of valid thermal readings, the highest reading in tenths of a degree Celsius, the local cap in kHz and an eligibility flag. Eligibility required eight online cores, fast-core mode, compositor binding mode 3 and no previous sleep. Shutdown and the thermal stop took precedence.

While the function returned true the thread requested the ordinary all-core mask instead of the fast-core mask. The thread used the existing change detection in `takeSettings` to avoid repeated writes. It did not change the configured fast-core preference. Entry requires ten consecutive qualifying samples. Each window lasts up to 200 samples and is followed by 100 samples off. The controller stops helping at 58 °C or when fewer than 42 readings remain. This experiment depends on a local thermal controller. The host fixture leaves the stock scheduler and clock policy unchanged.

## First login after each boot

| Observation | Fast cores | Temporary assistance |
|---|---:|---:|
| First Finder Metal open relative to loginwindow | 0–20 s | 0–10 s |
| First of two consecutive samples with each fast cluster below 90% | 130–140 s | 90–100 s |
| All three fast clusters at least 90% busy | 12 of 12 | 8 of 12 |
| Small cluster above 10% busy | 0 of 12 | 5 of 12 |
| Highest temperature in those 12 samples | 61.2 °C | 55.9 °C |
| Timed GPU job count increase from sample 1 to 12 | 6856 | 1735 |

The reference was the first `metal open` for `loginwindow`. Adjacent CPU uptime reports bracket each event. The samples are about ten seconds apart and use the busiest core per cluster. A process opening Metal does not say when its window accepted input. The owner reported a quicker login. The GPU counts show very different workloads, so the timing difference cannot be attributed to scheduling alone. A repeat should alternate both builds, match app restoration and starting temperature, and measure time to the first successful interaction.

## A later wake on the assisted build

The owner unlocked the tablet and opened a web page after a 678.949 s sleep. The first two Wi-Fi heartbeats showed scanning, then connected. A successful watchdog ping followed the exit and there were no power notification timeouts in that observation. The startup window had already ended before sleep. This does not establish a fix for the two longer stalls in the [wake observations](https://github.com/PolCPP/unixnu-y700-gen3/pull/19).

## Host check

Run from the repository root with a C++17 compiler.

```sh
c++ -std=c++17 -Wall -Wextra -Werror tests/clocks/startup-help.cpp -o /tmp/startup-help
/tmp/startup-help
```

The test exercises 256,000 steps plus interruption, cooldown, thermal and expiry cases. It makes no hardware requests.
