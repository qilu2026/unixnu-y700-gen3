# Build and test

Building needs an Apple silicon Mac, UniXNU and `uefi-sheng` at the commits in `upstream.toml`, LLVM 22 and files from the tablet. **Without those you can
still run the host tests below**, which is the quickest way to check a change.

## Tests that need only a Mac

From the root of the repository:

```sh
# rules for USB, light, cover, brightness curve
for t in usb usbport light cover curve; do clang++ -std=c++20 -o /tmp/t tests/extras/$t-test.cpp && /tmp/t || echo "FAILED: $t"; done
# the graphics' speed curve against made-up loads, and fingers spread evenly over the pictures
clang++ -std=c++17 -o /tmp/t tests/extras/gpucurve-test.cpp && /tmp/t | tail -1
clang++ -std=c++20 -O1 -fsanitize=address,undefined -o /tmp/t tests/extras/fingerbeat-test.cpp && /tmp/t | tail -1
# the panel's clock, found from the pictures; then the recording, `beat` and `warm` with the real sources cut out and run here (half a minute)
clang++ -std=c++20 -O1 -fsanitize=address,undefined -o /tmp/t tests/extras/panelbeat-test.cpp && /tmp/t | tail -1
python3 tests/latetrace.py | tail -1
# AirDrop: who is announced, what is announced, when sharingd starts afresh
clang++ -std=c++20 -Ipackage/wifi -Idrivers/Ath12kWifi/include -o /tmp/t tests/extras/awdlnodes-test.cpp && /tmp/t
# AirDrop: frames with spare bytes at the end
clang -std=gnu11 -Idrivers/Ath12kWifi/include -o /tmp/t drivers/Ath12kWifi/src/nw_p2p_awdl.c tests/extras/awdlspare-test.c && /tmp/t
# charge limit and passthrough: rules, a charger that loses and refuses messages, the gate for settings, System Settings' key
clang++ -std=c++17 -o /tmp/t tests/extras/charge-test.cpp && /tmp/t
# AirDrop: timetable and slots
clang -std=gnu11 -Idrivers/Ath12kWifi/include -o /tmp/t drivers/Ath12kWifi/src/nw_{p2p_awdl,awdl_proto}.c drivers/Ath12kWifi/tests/awdl_proto_test.c && /tmp/t
# deep sleep: graphics, display and storage going down and coming back, against pretended chips; also the graphics cut off after a hang
for t in gpurest screenrest ufspark; do clang++ -std=c++17 -o /tmp/t tests/sleep/$t.cpp && /tmp/t | tail -1 || echo "FAILED: $t"; done
# touch: fingers from two sources
clang++ -std=c++20 -Ipackage/input -o /tmp/t scripts/input-cases/touch-turn-test.cpp && /tmp/t
# login screen's turning, with a made-up sensor and display (also builds the tablet's program)
apps/login-turn/build.sh
# webcam: pictures, life of its two programs, the lens and its motor, the camera off before a sleep, and (only with the sensors' lists of your own tablet) the camera's steps.
# Run it alone: the part "programs" goes by the clock and once failed while many other tests ran
apps/webcam/test/run.sh
# inline assembly cut short by a semicolon
python3 scripts/check-tb321fu-asm.py package
```

The Wi-Fi driver has its own: see `drivers/Ath12kWifi/AGENTS.md` and `scripts/check-tb321fu-wifi-host.py`. The storage cases in `scripts/ufs-cases` run as
part of the kernel build (`scripts/build-tb321fu-source-storage.py`).

## The lab scripts expect this folder

The scripts in `lab/` are copies. They run from `~/unixnu-tb321fu`, **flat, not in a `lab` folder**, and expect:

```
~/unixnu-tb321fu/
  *.sh *.py              the files of lab/
  ws/device/             this repository
  ws/UniXNU/             UniXNU, with the patches applied by hand
  ws/out/                kernel, trust cache, seeds, add-ons, stage-*/, run-*/
  ws/nmbuild/            build folder of the graphics driver
  uefi-sheng/  bin/  venv/  clangbin/
  out/firmware-*/        built firmware
  keys/unique-chip-id    secret
  tablet/boot_a  tablet/live.dts
  avb/test/data/testkey_rsa4096.pem
```

They read `TB321FU_SERIAL`, `TABLET` (address), `ACCOUNT_FILES` and `PICTURES`. Some call `t.sh`, which is not included: a wrapper that runs one command on
the tablet, such as `ssh YOUR_TABLET "$@"`. The tests in `tests/power`, `tests/camera` and `tests/display` use an `ssh` configuration at
`rsh/conf` with a host named `tab`; write your own.

## Build

| Step | Command | Success looks like |
|---|---|---|
| Firmware | `scripts/build-tb321fu-firmware.py`, options in [PORT-REFERENCE.md](../PORT-REFERENCE.md#build) | its two check scripts pass |
| Kernel | in UniXNU: `./unixnu build kernel -D ../device --os macos-27.3-26C5035r` (`lab/kernel.sh`) | `kernel ok ... check PASS` |
| Graphics driver | `lab/build-metal.sh` | a new code hash |
| Sound plug-in | `scripts/build-tb321fu-audio-hal.py FOLDER` | `trust.json` with the hash |
| Webcam program | `apps/webcam/build.sh` | prints the hash. Build it with the kernel: the two belong together since 2026-12-30 |
| Login screen's turning | `apps/login-turn/build.sh` (in the lab `turn/login`) | prints the hash |
| Add-on, trust cache, image | `lab/pack-metal.sh` | `stage 7p READY` |
| Kernel and image only | `lab/build.sh` | `stage 7p READY` |
| Start menu | `lab/dual.sh` | `dual READY` |

Traps:

- Never run `kernel.sh` twice at the same time: both use the same tree. Do not edit driver files while it runs either.
- `lab/build.sh` makes the everyday image at 120 Hz with the start menu; `lab/run.sh dual` starts it from memory.
- After a change of kernel options, build twice. `kernel.sh` notices and says so.
- `lab/stage.sh` changes `device_tree` in `board.toml` while it runs and puts it back afterwards.
- `lab/pack-metal.sh` needs the built webcam program, the login screen's program, `private-camera/sensors.txt` and the video test program. Without them, take those entries out of your copy.
- `lab/pack-metal.sh` also builds UniXNU's stand-in for the services the kernel refuses (`scripts/absent-service`) and puts it into the add-on. **Leave it in:** without it macOS's power service hangs within the first hours.
- `lab/wifi-build.sh` and `lab/audio-build.sh` compile only that part, to find compiler errors early.
- In this fork, `package` uses `scripts/cloud-patches.py` for the full driver patches and the UniXNU changes listed in `patches.md`. Applying them does not establish feature parity with the maintainer's tablet. For a local check of pinned source trees run `python3 scripts/cloud-patches.py WORKSPACE --check` with Python 3.11 or later. Use `--flat` for sibling driver checkouts.
- Only `windows-check.yml` is a short host test. All workflows in this fork are manual. The larger package and userdata jobs require an age 1.4 public recipient at dispatch. Never enter an identity, device file, or serial. A blank Data size skips the seed job. A logical volume size must be determined from the actual storage layout. These jobs do not create a ready-to-boot tablet image.

## Start

```sh
./run.sh 7p 290        # load the image into memory, record the console
./start-macos.sh       # the same, and keep it running
python3 remote.py restart   # end it: back to fastboot
```

Order of stages: `1 2 3 4 4-smp 4b`, then `5a-hc 5a-smmu 5a 5c`, `6a 6b 6c-first 6c`, `7c-first 7c`, `7f-first 7f`, ... `7p-first 7p`. A `-first` stage carries
`data-reset=1` and empties the Data volume. The full table: [PORT-REFERENCE.md](../PORT-REFERENCE.md#stages).

A time given with `remote.py stay N` **replaces** the time left. `stay 5` means: restart in five minutes. It is no connection test.

## Tests on the tablet

`tests/README.md` lists them. The most useful after a change of:

| Change | Run |
|---|---|
| memory | `tests/gpu/surfclear.m`, `tests/gpu/memtest.m` |
| graphics driver | `tests/gpu/all.sh` with `NATIVE_METAL_DISABLE_DISK_CACHE=1`; `translator/sweep.py` on a Mac |
| graphics restart (`Gpu.cpp`, `GpuRest.h`, `Metal.cpp`) | `tests/sleep/gpurest.cpp` on a Mac. On the tablet, with nothing unsaved: `longjob check 40` and beside it `LONGJOB_LONG=1 longjob run 2500` (`tests/gpu/longjob.m`), then a deep sleep |
| ray tracing | all of `tests/gpu/ray`, see its README |
| the ray instruction (`0019`, `0021` to `0024`) | `tests/gpu/ray`: `both` and `sem`, small steps first, with `NATIVE_METAL_RAY_HARDWARE` not set, 1 and 0; `hw.mm` for the first experiment. See the same README and [ray-hardware.md](ray-hardware.md) |
| formats of layers and pipelines (`0018`) | the section on XR10 below, and Photos |
| how jobs are handed over (`0012`) | `tests/gpu/inlinewaiters.cpp` on a computer, then the wait for one job, idle and under load |
| graphics clock, cache, memory network | `tests/power/live.sh`, then `stress.sh`. The version before the fix froze here within seconds |
| the graphics' speed curve | `curve 1` against `curve 2` in turn, never against 0: `tests/display/series.py` for smoothness, `tests/power/consumers.py curve` for power, `tests/power/first.m` for the first job after a rest; `curvelow 145` under load for the freeze |
| video | `tests/video/tb321fu-video-test.m` |
| touch | `tests/touch/check.sh` |
| Wi-Fi driver, AirDrop | `tests/wifi-rest/run.sh` on a computer; on the tablet `passes=` in the console line `heartbeat` |
| kernel, add-on, `deny-exec` | `tests/ask.c`: both services must answer at once. Then **leave the tablet running for 95 minutes** and ask `pmset -g batt`: a fault that comes once an hour shows in no short test |
| power button, wake | `tests/wakepress/run.sh` on a computer (33 scenes); then presses by hand, and `sysctl -n kern.tb321fu_wakes` |
| sleep, camera | use the camera first, then `lab/more.zsh 12 12 600`, then the list "Pass only if" in [sleep.md](sleep.md#6-how-to-measure). `lab/sleeptest.sh` is the older test and does not look at the graphics |
| display | `lab/fps.py`, `lab/frames.py`, `tests/display/drag.sh` |
| who was late, `beat`, `warm` (`Tb321fuTraceRing.h`, `PanelBeat.h`) | `tests/latetrace.py` on a Mac first: does every moment really arrive? Then `tests/display/late.c` on the tablet, `late.py` on the Mac; its first lines say what is missing in the recording |
| USB drive | `tests/usb/readonly.c` first, so that nothing is written by accident |

## Pre-link cache check (Linux/WSL or macOS)

When reusing XNU's generated object directory for an offline link, audit every entry in its generated link.filelist before linking. A Mach-O cache can be from an older deployment target even if the paths and filenames look right. Run the read-only check with Python 3.10 or later, passing the actual generated build tree and object directory; use the target in the link rule (the example assumes iOS 27.0 for the arm64e XNU objects):

```sh
python3 scripts/check-tb321fu-link-objects.py --tree "$TREE" --object-dir "$OBJDIR" --platform 2 --version 27.0 \
  --extra-object version.o --extra-object nonlto.o \
  --extra-object lastkerneldataconst.o --extra-object lastkernelconstructor.o
python3 tests/extras/link-objects-test.py
```

Pass only extra objects actually present in the link rule. Any missing, foreign-tree, malformed, non-arm64e or deployment-mismatched object is a failure; regenerate that cache for the intended target before linking. This check does not build the kernel, validate static archives or replace the kernel/prelink checks. It reads no firmware and requires neither a Mac nor a tablet.

### XR10 fallback (pull request 3)

`patches/nativemetal/0018-xr10-client-fallback.patch`, by ainexur68, with two changes of ours. Apply all numbered NativeMetal patches in order, including 0018. This is a fallback for a client's drawable and pipeline, not exact support of packed XR10 textures: 552 and 554 become BGRA8Unorm (80), 553 and 555 BGRA8Unorm_sRGB (81), and native BGR10A2 (94) stays supported. Arbitrary XR textures stay unsupported.

What we changed in the patch, and why:

- The hooks on QuartzCore's and MetalKit's setters end in a tail call. The driver is built without unwind tables, so an exception from the setter could not pass a frame of ours, and the app ended although it had a handler.
- A format chosen before the layer has a device, and so before this driver is loaded, is replaced when the device is set.

On a computer: `python3 tests/gpu/xr10-fallback-test.py PATH/TO/patched/NativeMetal`.

On the tablet, with the patched driver, from the graphical session:

```sh
clang -fobjc-arc -framework Foundation -framework AppKit -framework Metal -framework MetalKit -framework QuartzCore tests/gpu/xr10-client-probe.m -o /tmp/xr10-client-probe
/tmp/xr10-client-probe
```

It draws a triangle and reads a pixel back: `bf 80 40 ff` for 80 and `e1 bc 89 ff` for 81. Look at Photos and at the desktop as well.
**Done on this tablet on 2026-12-30:** the probe passes, Photos shows a test picture large with 8 of 8 colours exact, and its editor works.
