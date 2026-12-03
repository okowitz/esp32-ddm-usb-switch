# Native unit tests — ESP32 DDM USB switch

The firmware's pure logic (no ESP-IDF, FreeRTOS or USB-stack
dependencies) is tested on the development machine, with Unity,
so a regression is caught before anything is flashed.

## Run

```sh
cmake -S tests -B tests/build
cmake --build tests/build
ctest --test-dir tests/build --output-on-failure
```

CI runs the same three commands on every push (see
`.github/workflows/build.yml`, `test` job).

## What's covered

| Suite | What it pins down |
| --- | --- |
| `test_frame` | UART link protocol (`firmware/host/main/frame.h`, shared with the emulator): CRC-8, frame build, byte-at-a-time parsing — round-trips, bad checksums, garbage/resync, unknown types, oversize lengths, sync bytes inside payloads. |
| `test_hid_parse` | Descriptor walking and layout parsing (`hid_parse.c`): collection-usage detection, report-ID detection, 12- and 16-bit mouse layouts, consumer array vs bitmap layouts, truncated descriptors, long items. |
| `test_convert` | Report conversion (`hid_parse.c`): mouse normalisation and clamping, consumer usage-to-bitmap mapping, Pause/Break stripping. These are the Dec 2, 2026 audit fixes — the tests exist so a later edit cannot silently reintroduce them. |

## How it works

The code under test lives in `firmware/host/main/hid_parse.{h,c}`,
a dependency-free module extracted from `hid_devices.c`. The
firmware's ESP-IDF build compiles the same file, so the tests run the
exact code that ships — there is no test-only copy. `frame.h` is
header-only and included directly. (The two `frame.h` copies — host
and emulator — must stay byte-identical; the parser tests use the
host's copy.)

Unity is vendored in `tests/unity/` (ThrowTheSwitch/Unity v2.6.1,
MIT) so the suite builds with nothing to install beyond a C
compiler and CMake.

## What's NOT covered — still bench-only

- USB enumeration and the TinyUSB / USB-host stacks (no emulator
  for them exists in this repo; TRMNL's `trmnl-sim` has no
  equivalent here).
- The emulator's dirty-flag / retry send path (`emu_main.c`) and
  its mouse-delta folding.
- UART electrical behaviour, timing, and the Pause re-arm window
  in `switch.c` (500 ms).
- The emulator's descriptor tables vs the `frame.h` consumer bit
  order — the comment in `hid_descriptors.c` is the check today;
  verify it by inspection when either side changes.
- Anything involving a real keyboard, trackball, hub, or PC.
