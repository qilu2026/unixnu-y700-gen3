# What works on this tablet, and how

**Experimental ZUXOS 1.5.10.184 branch.** GPU and BOE touch pins come from the
[TB321FU manifest](https://github.com/Nothing1024/y700-gen3-macos/blob/fbec736cc1cf4aa4bb7653f711f50c5c05c9d869/proprietary-files.txt).
The actual panel, firmware and boot device tree still require local verification. Use the separate CSOT branch for CSOT panels.

**Fork note, 2027-01-01.** All hardware observations below refer to the upstream author's tablet.
Cloud builds with TB321FU_TOUCH_ADDON=1 read the pinned Novatek firmware from the local add-on.
No device test has been performed for this variant. The empty sensor registry used for CI cannot establish sensor functionality.

Lenovo Legion Tab Y700 Gen 3 (TB321FU, "kirby"), 12 GB / 256 GB, stock Android 15 (ZUI 17.0.12.136), boot loader
unlocked, slot a. macOS 27.3 (26C5035r). State of 2026-12-31. "Works" means tried on the tablet, not only built.

All of it is in one version, the code in this repository, image `6074f619`, installed on the tablet on 2026-12-31 05:17. Many of the numbers were measured with earlier images, started from memory: [llm/state.md](llm/state.md#versions) says which.

**Faults of earlier versions, cured in this one** (the first: long test passed on 2026-12-31 with image `9f34a365`: 99 minutes, and it answered every time)**:** in all of them up to `ee9c4e47` macOS's power service stops answering some time after the start, mostly within 30 to 90 minutes, and stays so: the battery display stands still. A restart helps until the next time; see [below](#faults-found-on-the-way-useful-for-other-ports). Those from 2026-12-28 up to `505c2367` can keep one processor core busy for up to an hour when somebody nearby uses AirDrop, which costs battery and makes the tablet warm. From the first version with deep sleep (2026-12-28) up to `31ccadb7`, the graphics read large areas of memory 14 to 25 % slower after a deep sleep, until the next start (measured with `9c4ca88a`; the older ones have the same code). Up to `33434709` a graphics job of more than about 1 to 1.5 s freezes the desktop until a restart. Up to `9ecf03b7` the next deep sleep after the camera was used freezes the tablet: restart those first.

| Part | State | Where |
|---|---|---|
| Desktop, 8 cores, 11.1 GB of the 12 GB memory | works, Finder about 17 s after the kernel starts | `patches/xnu-12377`, `board.toml` |
| Graphics (Metal) | works, up to 903 MHz with the shared cache on; Geekbench 7's own checks passed at 834 MHz. See "The GPU stopped the whole tablet" below. A job of more than about 1 to 1.5 s is thrown away and the graphics start again: 6 of 6, back in 5 to 6 ms. Until then the picture stands still. A program that waits for each small job gets its result 17 to 20 % sooner than with `505c2367` (1000 dispatches in a job, idle tablet; under load only 1 to 3 %) | `patches/nativemetal`, `patches/unixnu/mesa-upper-bound.patch`, `package/gpu` |
| Graphics slower at rest, full speed in Game Mode | **the first works in our tests and is on since 2026-12-31 05:17. The second was never tried with a real game.** When nothing has happened for a quarter of a second the graphics go down from 903 to 500 MHz, and a finger or a job brings them back to the top at once. That saves about 0.22 W of 4.9 W with the desktop lit and idle (2026-12-31, the battery at rest, two pairs: 0.19 and 0.25 W). See "Speed at rest and in games" below | `package/gpu/GpuCurve.h`, `package/power/Tb321fuClocks.cpp`, `patches/xnu-12377/tb321fu-game-mode.patch` |
| Ray tracing | **experimental, off for apps**: `supportsRaytracing` says no, and only a program started with `NATIVE_METAL_RAY_TRACING=1` gets it. Compute functions use the chip's own ray instruction, everything else is software. In compute, vertex and fragment functions: triangles, boxes, curves, instances up to 32 levels deep, motion, intersection functions. 271,295 rays compared with an M3, 0 wrong (without curves); curves have their own test. No real app or game was tried. See "Ray tracing" below | `patches/nativemetal/0009` to `0011`, `0015` to `0017`, `0019` to `0024`, `tests/gpu/ray` |
| 3D | six SceneKit scenes look like a Mac's (41 to 47 dB), 100 to 690 pictures a second at 1280x800; WebGL 2 and WebGPU in Brave work | `tests/3d` |
| Photos | shows pictures large, and its editor works: a test picture with 8 colours came out exact, 8 of 8 (2026-12-30). Photos asks for 10-bit "XR" pictures, which this driver cannot store; it gets ordinary 8-bit ones instead, so there is no extended brightness or colour range. By ainexur68, with two changes of ours | `patches/nativemetal/0018` |
| OpenCL | works; no `printf`, async copies or image format queries | `patches/nativemetal/0007` |
| Display | 120 Hz, straight from the compositor's buffers; turning, brightness. A window dragged by a script: 0 to 3 late pictures of 119, since the compositor stays on the fastest core (37 to 98 before). Sizes other than 1280x800 start fine, their speed was not measured | `patches/ufs/0006`, `patches/gopframebuffer`, `package/power` |
| Touch | several fingers; tap, scroll, drag, pinch; places right at 0, 90 and 270 degrees | `package/input` |
| Automatic turning | works, from the motion sensor; an icon in the menu bar locks it (`defaults write local.turnscreen MenuBar -bool true`). The button for Control Center is built but **macOS does not start it**, see [llm/state.md](llm/state.md). The login screen turns too. Lying flat it comes up in the position of the last session (seen once); turning it by hand before the login was not tried | `package/audio/Tb321fuSensors.cpp`, `apps/turn-screen`, `apps/login-turn` |
| Wi-Fi | works, 93 to 150 Mbit/s measured; very slow while Finder's AirDrop window is open; after an AirDrop 1.7 to 2.2 MB/s at first and 3.9 to 4.9 MB/s 20 s later. Looks for a nearer access point when the link gets bad; not yet checked on purpose by walking around. After a crash of the Wi-Fi chip it comes back by itself: 6 of 6 crashes made on purpose, with Wi-Fi switched off 0, 0.3, 1, 3, 8 and 20 s later, within 40 s, the time switched off included. Its thread rests again when nothing is to do, see "One core was busy for nothing" below | `drivers/Ath12kWifi`, `package/wifi` |
| AirDrop | works in both directions with a Mac nearby; all times from 2026-12-30, files of 10 MB, from "Accept" until the file was there. **To the tablet:** set the tablet to "Everyone". 10 of 10 (image `93fe496f`), then 9 of 9 sends (image `2bdd77e3`; in a tenth round the test script could not press the Mac's button, so nothing was sent) in 0.5 to 11.7 s. The tablet was found in 1 to 5 s, the question came after 0.5 to 1.4 s, and the home Wi-Fi lost none of 200 pings in these ten rounds. A last check (image `11ea9ef5`): 2 of 2, found after 2 s, there after 1.2 and 1.7 s. Once in an earlier six sends the Mac did not find the tablet, see [llm/state.md](llm/state.md#open-problems-by-use). A question nobody answers is given up by the Mac after about 45 s. **To a Mac:** a MacBook's **lid must be open** (its AirDrop window need not be), and the two must have been connected once with the code the Mac shows. 5 of 5 (image `6bdd7953`): the question on the Mac after 0.4 to 0.6 s, the file there after 0.9 to 1.8 s, also when the window had been open for 30 s. With `11ea9ef5` the question came after 0.7 and 0.8 s; one file was there after 1.1 s with the right checksum, the other was not accepted because the test script missed the button. Checksums were compared with the image before (`0771f520`, also 5 of 5) and were right. macOS chooses the way by itself, sometimes the home Wi-Fi. With the lid closed the Mac still shows up on the tablet, but the question comes much too late or not at all. **After a deep sleep** of 300 s with the cable in, the Mac found the tablet in 3 s and the question came 0.3 s after the press. After a night with 28 short sleeps (cable in) two files of 10 MB arrived in 1.1 and 1.7 s. Not tried: an iPhone, a second tablet, the battery cost of the connections an idle Mac keeps open (about 5 small frames a second). `awdl=0` switches it off | `package/wifi/WifiAwdl.cpp`, `package/wifi/WifiAwdlCore.h`, `drivers/Ath12kWifi/src/nw_awdl_bridge.c`, `nw_awdl_proto.c` |
| Touch keyboard | works, typed into Terminal; its size follows the screen; needs the Accessibility permission again after each new build | `apps/touch-keyboard` |
| Bluetooth | works, keyboard paired | `package/bluetooth` |
| Speakers | work, held 18 dB below full (`audio-cap=18`) | `package/audio`, `hal` |
| Video decoder | H.264, HEVC, VP9, AV1 for QuickTime Player and Brave: 4K at 60 and jumps keep the full rate. Safari not tried. Needs the tablet's own firmware file, not included | `package/video`, `tests/video` |
| Brightness | the slider reaches the highest LED current the maker's driver uses; by eye that is around 500 nits, not measured. With automatic brightness on, macOS keeps the top third back in dim rooms; at 45 °C the driver returns to the normal maximum. The slider is brighter in the middle: half way gives the light that three quarters gave before | `package/power/Tb321fuBacklight*` |
| Automatic brightness | macOS's own, True Tone too, fed from the light sensor | `package/input`, `package/audio/Tb321fuSensors.cpp` |
| Storage | several reads and writes at once: reading 3169 MB/s, 94000 random 4 KB reads/s, writing 1930 to 1990 MB/s | `patches/ufs/0008`, `patches/ramblock/0004`, `docs/SPEED.md` |
| Closing the cover | the sensor is read; sleep by cover **not tried with a cover** | `package/power/Tb321fuCover.cpp` |
| USB accessories | a USB 3 stick works at 5 Gbit/s just by plugging it in (107 MB/s read, 33 MB/s written); tried in one socket and one way round, not yet with a hub or keyboard, nor after a start from the storage | `package/usb` |
| Microphones | both work, 48 kHz stereo; they run only while a program records | `hal`, `package/audio/Tb710fuMicHw.c` |
| Front camera | works in Photo Booth, 29.2 to 29.7 pictures a second, none late; FaceTime not tried. Needs the sensor's settings from your own tablet, not included | `apps/webcam`, `package/camera` |
| Rear camera | a second USB webcam, "Rear Camera": 29.2 to 29.7 pictures a second, none late, and switching between the two works both ways (2026-12-29). A second process of the same program (`--rear`) runs it, plugged in 3 s after macOS has opened the front one, or after 60 s. Only one camera runs at a time; a lock file sees to that. One picture was judged by eye on 2026-12-30, in weak light and in the usual landscape position: upright, not mirrored, natural colours, grain from the weak light. The focus motor is driven: the lens moves and an automatic focus is on. The focus works, judged by eye in Photo Booth on 2026-12-31. Photo Booth can use both cameras, one after the other (2026-12-31). **Not tried:** the other three positions, good light. Settings as for the front one, plus a part for the lens | `apps/webcam` |
| Macro camera | raw pictures only, for tests | `tests/camera` |
| Battery level, volume and power buttons | work. A press of the power button counts also while the tablet is falling asleep or half awake: the screen is asked for again until it is on. Two real presses after a deep sleep were right: one after 30.6 min (image `68bf4c5a`), and one after 23 min that was so short that the driver did not see the button down any more; the screen was on 222 ms later (`ee9c4e47`, 2026-12-30). The rest is checked on a computer, 33 scenes. **Not tried by hand:** a press together with Volume Down | `package/power`, `tests/wakepress` |
| Charge limit and passthrough (off by default) | work (2026-12-30). **Limit:** in System Settings > Battery with macOS's own slider (80 to 100 %), or 50 to 95 % with the plug icon in the menu bar or `kern.tb321fu_charge_limit`; the lower one counts. At 80 % it paused at 81 % ("Charged to 80% Limit"); going back to 100 % asks as on a Mac. Charging starts again 5 % below the limit. **Passthrough** (`kern.tb321fu_charge_bypass`): the charger feeds the tablet and the battery rests: 0 mA while the port delivered 3.9 to 5.0 W. Off again, it charged after 20 to 40 s. 45 s asleep in a pause: nothing used, still paused. **Limits:** a weak port and a heavy load together still draw on the battery. Once, after a pause, the port gave only about 1.3 W for 3 minutes and the battery the rest; it did not come again. Asleep below the limit the tablet charges past it until it wakes. Android, started while a pause was active in macOS (limit 75 at 87 %), charges again: 87 to 88 % within three minutes, the voltage rising (seen once). Not tried: taking the plug out and in during a pause | `package/power/Tb321fuChargeLimit.h`, `Tb321fuBattery.cpp`, `Tb321fuSmc.cpp`, `apps/turn-screen/charge.swift` |
| Battery health | System Settings shows Maximum Capacity 97 % and "Normal", from the gauge's own figures | `package/power/Tb321fuBattery.cpp` |
| Sleep and wake | deep sleep: cores, memory, graphics, display, storage, sound and Wi-Fi rest. Asleep after about 7 s; the graphics are back in 6 ms, Wi-Fi after 4 to 16 s, once 28. 15 of 15 sleeps were good, the longest 4 h 40 min, all with the cable in; then two more without it, about 30 min and 4 h. The memory rested 77 % of the time. **Battery: about 1.3 % an hour** (96 to 90 % in about 4.5 h without the cable, one measurement, read from the whole percents on the screen); an earlier step used 7.6 % an hour, the first version about 10 %. The chip's main supplies stay on. Also good with Photo Booth left open (two images): 45 s asleep, memory at rest 34.8 s of it, the picture back 283 ms after the wake. Versions up to `9ecf03b7` froze after camera use. How it works: [llm/sleep.md](llm/sleep.md) | `patches/xnu-12377/tb321fu-platform-sleep.patch`, `package/power`, `package/gpu/GpuRest.h` |
| PIN lock (optional) | a PIN instead of the password on the lock screen and after a start, from the OPPO Pad Mini project; also keeps two system programs from using a core each while nobody is logged in | `apps/pin-lock` |
| Password dialogs and lock screen | work | `package/KeyStore.cpp`, `patches/submodules/AppleKeyStoreState.patch` |
| Apps tried | Zed, VS Code, T3 Code, WordCraft, PhotoCraft, DBngin (Redis, PostgreSQL), Yerd, Vorssaint, Tinycast, TablePlus | |
| Start menu (macOS or Android) | written to `boot_a`; macOS starts without a computer, desktop after 65 s. Android chosen with the volume keys, recovery and the charging screen start through it too. The menu shows for 5 seconds at every start, then macOS goes on behind a logo with a bar; after going to Android and back with the volume buttons it shows its text instead. Menu, logo and bar are drawn across for a tablet held with the panel's top to the **left**, as macOS shows its picture. Our first turned version had the top to the right, so it stood upside down in the hand: check how your device is held before you turn anything. Now all three stand upright, judged by eye on the tablet (2026-12-30, image `2453a2e3`). Android starts through it at 97 and 98 % battery; at exactly 100 % Android hangs, Lenovo's own fault, see [TROUBLESHOOTING](TROUBLESHOOTING.md#android-hangs-with-a-full-battery) | `dualboot`, `scripts/pack-tb321fu-dualboot.py` |
| Restart and Shut Down from the menu | work: a restart is back on the desktop after 70 s; with a charger attached, shutting down ends in Android's charging screen | `package/power/Tb321fuButtons.cpp` |
| Bigger Data volume | works: 133 GB over two partitions | `patches/ramblock/0003`, `patches/ufs/0007` |

## Known faults

- Half precision numbers below 0.00006 count as zero, and 8-bit pictures are filtered with a little less precision than on Apple's
  GPUs: the Adreno 750 does both in hardware. Apple's Canny filter gives other edges in 2 % of the places.
- A kernel can keep at most 16 KB of its own arrays for each thread.
- Ray tracing is off for apps. Intersection function buffers, direct access to intersection results, rays from indirect command buffers and Metal 4 are missing. The Adreno
  750 has hardware for it; it helps in compute functions, not yet in vertex and fragment functions, with motion or with curves.
- A graphics job cannot be interrupted: the picture stands still while a long one runs. After 1 to 1.5 s it is thrown away. The program is not told; its results are just missing.
- Not translated: mesh and object functions, tessellation, image blocks, `bfloat`, barycentric coordinates,
  `interpolate_at_*`, `get_sample_position` and command buffers encoded by the GPU. `tests/gpu/translator/sweep.py` lists
  them again from about 930 small shaders.
- `git` and the compilers need Apple's command line tools, which ask for a licence.
- Changing the account password was not tried since the key store works.
- One memory access takes 182 ns, 101 in Android, though the memory runs at its highest clock. Cause unknown.
- 180 degrees and an unplugged charger were not tried.
- After a USB stick was unplugged and the tablet had slept, the Mac no longer saw the USB console. Restarting the port with `kern.tb321fu_usb`
  (2, then 0) brought it back. `consoleCare()` in `package/usb/Tb321fuUsbWake.cpp` should do that by itself; it has not been needed yet, so it is untested.
- After Wi-Fi is switched off and on, the first join can take about 10 s.
- The port wakes by itself when a computer or charger is plugged in and rests again 5 s after the cable is out (2026-12-29): a computer saw the
  tablet after a start from the storage, about 2 s after the port was put to rest by hand (5 of 5), and after two unpluggings. Before, a computer
  saw nothing after a start from the storage. Not tried with it: a USB stick after such a start, and a deep sleep.
- Two notices "App Background Activity" come up at each start, from the two halves of Turn Screen. Only cosmetic.
- `audiomxd` and `configd` use a core each at the login window until somebody logs in: a fault of macOS, held back by the PIN lock's helper.

## Ray tracing

Experimental, and off by default. The Metal driver traces rays with our own box tree and our own walk through it. In compute functions the walk asks the ray tracing unit of the Adreno 750 which boxes a ray meets; motion, curves and rays from vertex and fragment functions are ordinary shader work.

- **Switch it on** for one program at a time, from Terminal: `NATIVE_METAL_RAY_TRACING=1 /Applications/Some.app/Contents/MacOS/Some`. Without that nothing changes.
- The driver still answers "no" to `supportsRaytracing`, even when it is switched on. Apps that ask first will not use it. It is for tests and for programs that try anyway.
- **What works:** triangles, bounding boxes, instances, instances of instances (up to 32 levels), motion of primitives and instances, curves, intersection functions and their tables, intersectors and intersection queries, in compute, vertex and fragment functions; building, refitting (a rebuild), copying and compacting structures.
- **Curves** (since 2026-12-31): every basis Metal has, round and flat, with all kinds of ends. Only the point where a ray enters a curve counts, as on a Mac. **Limits:** at a sharp kink about 1 ray in 1000 misses the curve or takes the second place where it meets it. A bent flat curve is calculated exactly, while Apple cuts it into straight pieces, so the edges differ a little. An intersector that names curves neither in its tags nor in its types meets none. Control point numbers that do not fit the basis are refused.
- **What does not:** intersection function buffers, direct access to intersection results, rays from indirect command buffers, Metal 4. A structure or shader the driver cannot handle is meant to give an error, not a wrong picture. **When several command buffers are on their way, the error can land on a neighbour of the one that caused it.**
- **How it was checked:** our own test programs (`tests/gpu/ray`) on the tablet, against an exact calculation and results from an Apple M3. In the main test 271,295 rays were compared with 0 wrong; one more lay on an edge, where both answers are right, and at 41 the exact calculation agrees with the tablet and not with the Mac. The other programs: render stages 25 checks, objects and tables 77, nested instances 61, motion 74, all right (image `ee9c4e47`). With the ray instruction all of them were run again, three times each (boxes by the chip, boxes and triangles, all in software), and a new program that traces the same 1.1 million rays both ways found no ray different (image `cf60bb6a`, 2026-12-31). Curves: 71 checks on the tablet, all right (image `cc5cec3e`), 76 on the M3; a check passes when at most 1 ray in 200 differs, and at most 1 in 2000 of all. **After that the shaders were made shorter again (`0020`); that version, with a longer test of 82 checks: all right (image `31ccadb7`, 2026-12-31: `curves` 82 of 82 checks right, short and full (41 and 74 s); `sem` 271,295 rays, 0 wrong (51 s), and as many again with the geometry types known only at run time, 0 wrong (58 s)).** No real app or game with ray tracing has been tested.
- **Speed,** measured on the tablet in our small test scenes, in compute functions: about 14 million rays per second in a single structure, 7 million with instances, 2 million with intersection functions (**in software, with a version of 2026-12-30; not measured again** since the walk became faster). Fragment functions can take several times as long. Building a structure of a million triangles took 0.14 s. That is enough for still pictures and simple effects, not for ray traced games. **Scenes nested several levels deep and scenes in motion are right, but their speed has not been measured.**
- Long dispatches and render passes with rays are divided into short jobs, so that the picture goes on.
- **The chip's own ray instruction** (`patches/nativemetal/0021` to `0024`): all scenes of our main test take the graphics 2.6 s in place of 5.5 s in software, one structure of 100,000 triangles 163 ms in place of 565 ms. Tiny scenes gain nothing, some take longer. `NATIVE_METAL_RAY_HARDWARE=0` switches it off. **Known limit of the software way:** with 3,000 long triangles that all reach across the scene and every hit counted, one piece of work takes 0.1 s, and the picture waits that long. By the instruction it is 0.04 s. A first experiment (`0019`) reached 10 to 15 times, with a program that knows opaque triangles only; ordinary programs do not get that. For people who want to use it elsewhere: [llm/ray-hardware.md](llm/ray-hardware.md).

## Speed at rest and in games

New since 2026-12-31 05:17. Everything here has a switch ([llm/switches.md](llm/switches.md)). **The slower graphics at rest are on after a start** (argument `tb-curve=2`); back with `scripts/tb321fu-remote.py set curve 0`, for good with `tb-curve=0`. `beat` and `warm` below are off.

- **Slower at rest.** Until now the graphics ran at 903 MHz all the time, also when nothing moved. With the curve (`curve 2`) they step down to 500 MHz after 250 ms without work, 700 ms after the last touch, and only while nothing runs. They are woken by the finger or the job itself, not by a look every so often, and go straight to the top. If the rest was too short, the next wait is twice as long, up to 4 s.
- **What it saves:** about 0.22 W with a lit, idle desktop (4.87 against 4.65 W). The graphics as a whole take about 0.49 W there, so more than that cannot be saved in them.
- **The screen's light costs far more:** full in place of half brightness is 1.6 W. The whole tablet takes 4.8 to 4.9 W with an idle desktop at 59 % brightness.
- **What it costs:** in our speed test the middle of three runs lay within 1.4 % for all 24 figures, with and without it. Small single jobs: no difference that can be told from chance. A change of speed is answered after about 0.1 ms, 0.16 ms at most. The first job after 20 to 1,500 ms of rest: no difference seen, about 0.5 ms for a small and 0.8 ms for a large one either way (two rounds each; by calculation it could be up to 0.1 ms, which such a test does not show).
- **Smoothness: no difference seen.** Scrolling with a finger that the kernel moves 120 times a second, each time after 4 s of rest, 20 pairs in random order: 3.7 % of the refreshes missed at full speed, 4.7 % with the curve (p 0.81). The system itself was the cause for 30 of 4,540 pictures against 32 of 4,419. From the finger to the first picture 60.6 against 60.0 ms. A true difference of up to about 5 points could still hide in that. A window dragged by a script: 0.7 and 0.8 % late with it, 1.0 and 0.9 % without. (An older test after 30 s of rest, with a finger of only 60 places a second, had looked worse with the curve; it was not repeated.)
- **No freeze** in 45 s of random changes of speed under the load that used to stop the whole tablet (2,277 changes).
- **It does not know every sign of life:** the driver hears the touch screen, not a Bluetooth keyboard or touchpad. There the first picture is the first sign. A blinking cursor keeps the graphics at full speed: smooth, but nothing is saved.
- **Game Mode.** macOS marks a game's process when it switches its Game Mode on. The kernel now counts such processes, and while there is one the graphics stay at 903 MHz. **No real game was ever started to try this**, and we do not know whether macOS switches Game Mode on by itself on this tablet. With the curve off it changes nothing, because the graphics are at the top anyway.
- **Full speed by hand:** `sysctl kern.tb321fu_full=60` holds it for so many seconds, 120 at most. Whoever is logged in may set it. The heat protection stays in force in every case. Tried on the tablet: from 500 to 903 MHz at once, for the time asked, then back.
- **Late pictures, tools and two more switches.** The kernel can note the moments between two pictures, and a script names a cause for every refresh that got no new picture: the finger, the app, the compositor or the graphics (`tests/display/late.c`, `late.py`). In our two longest scrolling tests 3 to 6 % of the refreshes were missed, mostly because the app had nothing new to draw; the system was the cause in 0.7 to 1 %. In shorter tests that share was 0.6 to 5 %, and we do not know why it varies so much. `beat 1` spreads the finger's places evenly over the pictures, as Android does: in our test the first picture came 3.7 ms later and more refreshes were missed (8 points, p 0.021, one series). `warm 5` wakes the compositor's core just before each picture: no difference seen in 12 pairs. Both stay off.

## Memory
- The memory outside the loader's window is adopted page by page (`patches/xnu-12377/tb321fu-memory-outside.patch`). Those pages must count as
  DRAM in `is_dram_addr`: otherwise write-combined buffers, which every window has, are mapped as device memory and apps die with
  `EXC_ARM_DA_ALIGN` in `memset`. Ordinary memory tests do not show it, `tests/gpu/surfclear.m` does.
- The kernel was sized like an iPad's: programs were stopped, smallest first, when compressed memory reached the size of the real memory, with
  most of the swap still free. `tb321fu-mac-compressor.patch` gives it a Mac's sizes (4 times the memory, 32 GB of swap) and stops only the
  largest program, and only when compressor and swap are really full.

## Faults found on the way, useful for other ports

- **macOS's power service hangs for good some time after the start (all versions up to `ee9c4e47`).** Worth a look in every port that uses UniXNU's kernel.
  - *What you see:* everything is well at first. Later, mostly within 30 to 90 minutes, `pmset -g batt` never returns, the battery display stands still, and Screen Sharing may time out. Nothing crashes, and the log says nothing at that moment. Only a restart helps, until the next time.
  - *Why:* the kernel refuses two of Apple's services on purpose, `mobileactivationd` (there is no Secure Enclave that could prove who the device is) and `cryptexd`: boot argument `deny-exec`, with both as its default. `launchd` then tries each of them again every 10 s, and **keeps the requests of everybody who asks them**. Who asks waits for ever. Once an hour `powerd` runs a check that asks `mobileactivationd`, and after that it answers nobody.
  - *Proof* (`ee9c4e47`, 2026-12-30, about 39 minutes after the start, 23 of them in deep sleep, and half a second after the wake): the activity `com.apple.powerd.dofu-monitor`, due every 3600 s, begins at 22:40:32.576; 6 ms later `powerd` opens a connection to `com.apple.mobileactivationd`; its last line in the log is from 22:40:32.607, while the rest of the system goes on writing. `launchd` writes `Service could not initialize: posix_spawn(/usr/libexec/mobileactivationd), error 0x1 - Operation not permitted` every 10 s. We followed one such case to its cause.
  - *Cure:* UniXNU has the answer, a small program `unixnu-absentd`. If it exists at `/private/var/ngpu/bin/unixnu-absentd`, the kernel runs it in place of the refused service (`exec-stand-in`), and it closes each connection at once, so who asks gets "no such service" and goes on. **Our pack script never put it into the image.** Now it does (`lab/pack-metal.sh`), and `scripts/check-tb321fu-payload.py` knows the file. The kernel needed one more change here: `launchd` announces the job as one of the system's own, which only a program on the system volume may be, so our program was refused as well; it is now checked like our other jobs (`patches/xnu-12377/tb321fu-exec-stand-in-launch-type.patch`).
  - *Checked on the tablet* (image `9f34a365`, the same kernel as now): both services answer "refused" after 0.6 ms, and each is started once instead of every 10 s (`tests/ask.c`). Whether the power service still answers after 95 minutes: yes, for 99 minutes. At 00:30:33 its hourly job asked the refused service, had the error after 1 ms (`Failed to get activation state`) and went on.
  - *With an older version:* restart when the battery display stands still.
- **One core was busy for nothing (2026-12-28 to 2026-12-30).** Two devices agree on long runs of packets with small action frames (block ack). Our Wi-Fi driver answers them only while AirDrop's fast path is up. One that came from a
  neighbour while the path was down stayed in the queue, counted as work, and the driver's thread never slept again until the path came up, up to an hour later: 98 % of a core, a warm tablet, battery lost. **It is in every version from
  2026-12-28 up to `505c2367`.** Now such a frame is thrown away after 400 ms and counts as work only while the path is up (`awdl_ba_rx_expire_locked` in `nw_awdl_bridge.c`). On a computer the old code goes round 3,000,000 times a minute,
  the new one 58,824 times, which is its ordinary wait of 1 ms (`tests/wifi-rest`). On the tablet the line `heartbeat ... passes=` now shows it: at most about 27,000 in 30 s.
- **A press of the power button could be lost.** The driver asked macOS for the screen at most once. While the system was still on its way into sleep, or awake with the screen dark, or when nothing said what had woken it, that was too early or
  did not happen at all, and the screen stayed black. Now a press is a wish for the screen: the driver asks every 1.5 s until the screen is on and gives up after 20 s, so that a tablet that cannot light may sleep (`package/power/Tb321fuPowerKey.h`).
  The old code fails 15 of the 33 scenes of `tests/wakepress`, the new one none. `sysctl -n kern.tb321fu_wakes` lists the last eight wakes and who caused them.
- **Fragment functions with `[[early_fragment_tests]]` ran for hidden pixels too.** What they wrote to buffers was then wrong. `patches/nativemetal/0013`, `tests/gpu/ray/early.mm` (112 checks, needs no ray tracing).
- **Buffers made resident by a residency set were forgotten after a long command buffer was split.** `patches/nativemetal/0014`.
- **Photos had no large picture.** An app may set its layer to the formats 552 to 555 (10-bit XR). The driver said it supports them, but made neither the pictures nor the pipelines. Now the layer and the pipeline get the 8-bit formats 80 or 81,
  both together, since a pipeline of one format draws nothing into a picture of another; a texture of such a format is still refused. `patches/nativemetal/0018`, `tests/gpu/xr10-client-probe.m`.
- **The desktop froze for good after one long graphics job.** Every 500 ms the driver looks whether the graphics got on, and it sees only how far the command processor has read. During one long
  job that stands still, so after 1 to 1.5 s a healthy job counted as a hang. The part that should then restart the graphics (`restartHook` in `package/gpu/Metal.cpp`) always answered "unsupported",
  and from then on the driver refused every program. The log shows that the chip finished the "hung" job by itself. Now the command processor is stopped, the way to the memory is emptied, the
  graphics' controller takes the core's power away, and it comes back the way it does after a sleep (`tb321fu_gpu_mend` in `Gpu.cpp`, `cut` in `GpuRest.h`). Only the job that was too long is lost, the others are
  given again; one that finished at the last moment may run twice. On the tablet: jobs meant to last 2500 ms were stopped after 1.06 to 1.26 s, 6 of 6. A second program beside them had 0 of 905 jobs wrong and waited
  1.26 s at most. **Not tested:** a real hang, and the way by force when the controller does not answer. Tool: `tests/gpu/longjob.m`.
- **The tablet never came back from a deep sleep.** The bootloader leaves the clock of the debug trace unit (QDSS) half on. Once all requests for the chip's inner network
  are gone, that network then never returns, without a message. Two messages to the always-on processor, "on" and "off", once per start, cure it. Then two more had to
  be off entirely, not only idle, before the memory could rest: the graphics with their controller, and the PCIe link of Wi-Fi. The whole story, the sequence and a way for
  other tablets: [llm/sleep.md](llm/sleep.md).

- **The tablet froze in the first deep sleep after the camera was used.** Stopping the camera left its power switch, its memory network and its requests on, and it lowered the
  request for the multimedia path to the memory (MM0) that the display lives on. In the sleep that path goes away, and with a network still open on it the chip never came back; the watchdog restarted it.
  Without camera use before, sleeps were good; after camera use it froze both times it was tried; with the cure it came back, each time. The program now switches all of the camera off 4 s after the last picture and leaves
  MM0 alone, and the kernel does the same on the way into a sleep if the program could not (`package/camera/Tb321fuCameraOff.h`). [llm/sleep.md](llm/sleep.md#the-camera-left-on).
- **The rear camera's pictures were two pictures old.** The camera's writer keeps a queue of addresses: on this tablet it is two places behind the one named last, which the program took for the newest. Now the place whose last line has changed is taken. Fixed for both cameras.
- **The GPU stopped the whole tablet.** Reading an area larger than its own cache (about 1.5 MB) at full speed, it took the tablet down within
  seconds, no fault, no message. The queues of the GPU's ports at the memory network (GEM NoC) were not in the order Linux gives them
  (`interconnect/qcom/sm8650.c`): the GPU's page-table walks waited behind its own data. `package/power/Tb321fuSystemCache.cpp` sets them when the GPU
  starts. 30 rounds of the test passed; with the old order put back it stopped at once at the same step.
- **AirDrop was never seen by others.** `bluetoothd` asks a Broadcom chip for its own advertising commands, which this chip lacks, and then holds
  every advertisement back ("Stack is not ready"). `bt_pcie_srs=2 bt-transport-override=3` make it use the standard's extended advertising
  (found by Y700-5th-Gen-macOS and onepluspad-2pro-macos); `Tb321fuBtHciShim.h` then lets the chip answer those commands itself. The Wi-Fi half
  then still missed the other device: a channel switch takes about 30 ms here, half a slot. The driver now listens for a whole round when it knows
  nobody, and tunes in ahead of each slot when it does.
- **AirDrop lost packets and waited.** Two faults of our driver, both on AirDrop's fast link. (1) While that link is up the tablet hears none of the
  other device's timetable frames, so it kept the timetable from before the transfer, often an idle one with 1 to 3 of 16 slots where the Mac really
  used 10. Replies were held back for those few slots, and the transfer stalled. Now a reply goes at once after data was heard, and each slot in which
  data was heard counts as part of the timetable for about three rounds (`nw_awdl_proto_note_heard_slot`). (2) The Mac packs two packets into one radio
  frame (A-MSDU). Both carry the same sequence number and the same Retry bit, and the duplicate check went by these two: of every repeated frame the
  second packet was thrown away. Now only a packet with the same content is dropped (`awdl_rx_sum`). With both cured, and
  the next two as well, 10 of 10 files of 10 MB took 0.5 to 2.8 s.
- **AirDrop at a quarter of its speed.** Two devices agree on sending long runs of packets (A-MPDU) with a block ack offer and its answer (ADDBA), and these
  are action frames. While the fast link was up the firmware's receive filter dropped them (our filter mode 0), so the offer was never answered, and the Mac
  stayed with pairs of packets (A-MSDU): at most about 1900 frames a second instead of 3000 to 7500. Filter mode 8, the ordinary filter plus action frames for
  us, into the ring buffer only, lets them through (`drivers/Ath12kWifi/tools/patches/ath12k-awdl-offers-while-up.patch`). It is on for the first 20 s of each stay and as long as pairs come.
- **AirDrop to a Mac was slow because of a block ack session.** Without a session the chip merges packets by itself, up to 122 in a frame, 4600 to 12200 packets a second. With one it merged none: 709 to 1236 a second.
  So the driver starts without a session, and rebuilds the peer when one appears. That took 10 MB from 9 s to 1.2 s (measured twice with image `20b2facf`).
- **The tablet did not hear a Mac that was there.** Outside its fast stay a Mac is heard on channel 6 only, in slot 8 of its 16. The driver now listens there before a send; a short round takes about a quarter of a second, a whole one 1.4 s.
- **Frames of a Mac on 5 GHz were thrown away whole.** One or two zero bytes follow the last piece, and our reader took that for damage: 44 to 77 frames of a stay lost, 8 to 19 taken. Now such an end is cut off, anything else that
  does not add up is still refused. On the tablet no more frames were refused for it (image `d2304456`). Host test: `tests/extras/awdlspare-test.c`.
- **A press after a pause waited 49 s.** The fast link had been given back after 6 quiet seconds, and only a frame from the other side opened it again. The question went out over single visits, of which a third got lost. Now a waiting frame
  of ours opens the link while a send window is open. Channel 6 and the data channel also take turns now; before, whichever came first kept the radio.
- **After a crash of the Wi-Fi chip every join failed until a restart of the tablet.** Scans worked, so the radio looked healthy. The interface had been closed in the middle of the chip's restart, and then nobody woke the send queues: the
  first frame of each join waited for ever. Two more traps in the same place: one failed attempt to switch the radio on was never repeated, and a flush waited three times 5 s, with the locks held that the chip's restart needs.
  `drivers/Ath12kWifi/tools/patches/ath12k-awdl-chip-restart.patch`, `ath12k-flush-dead-chip.patch`, `nw_mainline.c`. `remote.py set airdrop 99` crashes the chip on purpose.
- **System Settings showed no charge limit and 0 % capacity.** macOS decides once, when `PowerUIAgent` starts, whether a limit is supported; our battery appears some seconds later. `supports-lotx = 1` in the device tree (`board.toml`) answers in
  its place. The agent also keeps its settings in NVRAM, and programs that wrote through `/options` reached an empty device-tree nub that refuses, not the real `IODTNVRAM` (`patches/submodules/ArmDTPlatform.patch`). NVRAM here is memory only
  and lost at a restart; it got more room (6 KiB, `patches/unixnu/nvram-room.patch`). The capacity needs `FeatureFlags` 0x400 in the battery's data, "the gauge knows it itself".
- **AirDrop stood still for 14 to 17 s.** Nothing of ours was acknowledged although the Mac was heard, until the firmware itself reported the peer as lost.
  The driver now rebuilds the peer after 4 lost frames in a row over 1.5 s, if it was heard in the last 2 s, and at most every 3 s. In the ten sends above
  this happened once, and the file arrived.
- **AirDrop found nobody, or showed no question.** Several causes, one after the other; [llm/lessons.md](llm/lessons.md#airdrop) lists them. The one met
  every day: the Mac's `rapportd` keeps its connection to the tablet open after its AirDrop window has closed. If the way there is lost meanwhile, every new
  connection to the same port fails until the tablet has new ports. So the driver ends the tablet's `sharingd`, and macOS starts it again, but only after
  30 s without a single frame of a connection for us, and never while the fast link is up or somebody looks for a recipient on the tablet.
- **A wait of 5 s in `sharingd`, `BlueTool`, Control Center and AirPlay.** `libMobileGestalt` looks for a service named `AppleDiagnosticDataAccessReadOnly`, the
  factory data of a Mac, and waits 5 s when there is none. `package/power/Tb321fuBattery.cpp` publishes an empty one, and the answer comes at once. How
  much sooner things are ready after a start was not measured.
- **Three Safari helpers were refused every 10 s, our own mistake (2026-12-28 to 2026-12-29).** `patches/ufs/0009-tb321fu-internal-disks.patch` keeps
  the disk with Safari (the App cryptex) where the kernel mounted it, at a hidden path, `/System/Volumes/Preboot/Cryptexes/App`. That cured the two
  disks on the desktop, but programs from Apple carry launch constraints, and there `launchd` does not take them for system services. macOS therefore
  refused `SafariBookmarksSyncAgent`, `PasswordBreachAgent` and `guidedbrowsingd`, and tried again every 10 s. Safari itself opened, so nobody noticed.
  `patches/xnu-12377/tb321fu-app-cryptex-services.patch` lets programs that `launchd` starts from this one disk count as system services, but only while
  it is mounted read-only at that path and the storage driver checks its blocks against Apple's hashes. Then all three ran, with no refusal
  (2026-12-29, started from memory). To check: `grep "Launch Constraint Violation (enforcing)"` in the console log.
- **USB devices made by programs had a sleeping port.** They hung in the power tree below the root, not below their controller, which therefore
  never woke. `patches/submodules/ArmDTPlatform.patch` attaches each USB device to the nearest controller above it.
- **Two USB-C sockets, one controller.** The device tree has a single USB controller, signal repeater and redriver for both, so only one socket can
  carry data at a time.
- **Divisions of `short`, vanished comparisons.** Mesa's `nir_range_analysis.c` took a negative 16-bit or 8-bit number
  shifted right as positive, and bounded a wrapping product by the constant's largest multiple. `nir_opt_uub.c` tested an
  opcode after it had been rewritten. `patches/unixnu/mesa-upper-bound.patch`.
- **8-bit conversions.** `ir3_cf.c` folded a conversion to 8 bits into an instruction other conversions still read at
  more bits, and judged later uses by what an earlier one wanted. Same patch.
- **Shader cache.** The driver's cache on disk was keyed on a number written by hand, so a fixed driver kept using the
  broken shaders. It now uses the bundle's UUID (`patches/nativemetal/0008`). Before trusting a driver test, set
  `NATIVE_METAL_DISABLE_DISK_CACHE=1`.
- **Buffers over 256 MB.** An Adreno buffer descriptor reaches 2^27 elements, and the driver's elements have 2 bytes: beyond 256 MB
  writes wrapped around to the start of the buffer, without any error. Geekbench's feature matching has a buffer of 573 MB and found 44
  matches, not 180. Kernels with such buffers now use full addresses (`patches/nativemetal/0008`, `tests/gpu/bigbuf.m`).
- **Libraries of ad hoc signed programs.** The kernel's embedded configuration forces library validation on every process, so Python
  or Homebrew programs could not load their own modules. `patches/xnu-12377/tb321fu-library-validation-as-macos.patch`.
- **Scans inside branches.** Mesa parked too few lanes at a second branch out of a block, and the last lane of each group of eight lost
  its part of a prefix sum (`patches/unixnu/mesa-upper-bound.patch`).
- **`write(color, place, level)`** wrote level 0 whatever the level; gradients in compute shaders were shared by four pixels; `bias`
  was dropped outside fragment functions (`tests/gpu/pyrtest.m`).
- **Streaks in icons.** Surfaces redrawn by the processor were not cleaned from its cache before the GPU read them, and
  the other way round (`patches/nativemetal/0006`, `tests/gpu/surftest.m`, `surfback.m`).
- **Early page tables.** The boot code has 16 pages for the first table, enough for 6 GB; with more the kernel stops
  before it can print anything (`patches/xnu-12377/tb321fu-4k-bootstrap.patch`).
- **Assembly.** Apple's arm64 assembler takes `;` as the start of a comment: `"isb; mrs ..."` is only the `isb`.
  `scripts/check-tb321fu-asm.py` looks for it.
- **Interrupt controller.** The hypervisor emulates it: device registers there need plain single loads and stores.
- **Uneven frames.** The scheduler treats all cores alike, but the compositor needs twice as long on the two small ones.
  `tb321fu-fast-cores=1` keeps work off them.
- **App paths.** With the Data volume mounted without its system mark, `/Applications/X.app` resolves to
  `/System/Volumes/Data/Applications/X.app`, and apps with system extensions refuse to run "outside Applications".
  `patches/xnu-12377/tb321fu-data-volume-mark.patch`.
- **Restart with the display's address translation on** ends in the chip's emergency mode (9008, black screen). Volume Down
  and Power held 10 to 20 s leave it. The reset hook now gives the display back first.
- **A pin's address.** This device tree puts the pin controller at 0xf000000, but its pins begin at 0xf100000. A read at the wrong place
  resets the tablet at once.
- **Slow threads.** The scheduler takes all eight cores as equal, so a lone busy thread sat on the fastest one a third to half of the time.
  `patches/xnu-12377/tb321fu-prime-core.patch` moves it there: 97 to 98 %.
- **VideoToolbox.** HEVC is refused unless the decoder's list names `VTDecoderCapabilities`. Do not drain the chip in the middle of a film:
  later pictures break. Closing a session waits for ever for each picture not handed back: UniXNU-baldur's `video-hevc-cancel.md` explains
  why. The driver must return from the `dinv` call at once, hand over what is left, wait until macOS confirmed it, and only then answer
  (`endMain` in `VtHost.cpp`). `tests/video/cancel` shows the hang on a computer.
- **The Data volume's role.** Made without Apple's installer, it has no APFS role. `CacheDelete` then rejects it: the moving wallpaper's
  extension crashes 15 s after each start and the desktop turns grey. `diskutil apfs changeVolumeRole <volume> D` cures it, also on the
  mounted volume. `lab/role` takes the role away again from TWRP, should macOS not start (it did).
