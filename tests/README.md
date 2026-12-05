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
| `test_convert` | Report conversion (`hid_parse.c`): mouse normalisation and clamping, consumer usage-to-bitmap mapping, Pause/Break stripping, NKRO bitmap-to-boot conversion (`hid_nkro_convert`), and lock-key detection (`hid_report_has_lock_key`, Dec 4, 2026 — Caps/Num/Scroll in the six key slots, including a Caps press converted from the K70's NKRO bitmap). These are the Dec 2, 2026 audit fixes — the tests exist so a later edit cannot silently reintroduce them. |
| `test_emu_mouse` | Emulator mouse-delta folding (`emu_mouse.c`, extracted from `emu_main.c` Dec 3, 2026): buttons take the newest state, deltas sum, repeated folding clamps at +/-127 instead of wrapping, wheel/pan fold independently, opposite directions cancel. |
| `fuzz_driver` | Seeded random-input driver (not Unity — a standalone `main`): 50,000 fixed-seed iterations feeding random streams, checksum-repaired mutated frames, and random/mutated descriptors (including mutations of the real K70/trackball fixtures) into the frame parser and the HID parser/converters, checking no crash/hang plus round-trip exactness and converter invariants. Deterministic — seed `0x20261203`, runs in ~0.1 s. No libFuzzer on this VM, so plain gcc + ASan/UBSan catch the memory errors; rerun with a different `FUZZ_SEED` for a fresh input set. |

## Real-device fixtures

`tests/test_descriptors.h` also carries the exact descriptors
captured Dec 3, 2026 from Jason's own hardware with `usbhid-dump`
(source capture: `~/workspace/user/files/hid-captures.txt`):

- Corsair Vengeance K70R keyboard (`1b1c:1b09`) — three interfaces:
  boot keyboard (8-byte reports), consumer/media keys (array form,
  two 16-bit usages), and an NKRO bitmap keyboard (15-byte
  reports). The HOST claims the NKRO interface and converts its
  reports to boot format (`hid_nkro_convert`, added Dec 3, 2026):
  the K70R sends normal keys and Pause only on NKRO, so the old
  claim-boot-only design would have seen zero keystrokes.
- CST Laser Trackball (`5332:1400`) — 5 buttons, 8-bit signed X/Y/
  wheel, 4-byte reports.

None of the four has a report ID. The tests prove the parser and
converters against the hardware that will actually be on the bench,
including the K70's media-key array form and the trackball's exact
button/axis layout.

Live reports captured the same day (`usbhid-dump -e stream`) are
also pinned down as converter tests: the trackball's real button
presses, ball rolls (X/Y -2) and wheel +1/-1; the K70's media keys
(Stop/Next/Previous as single-usage reports, volume roller as rapid
press/release pairs); the boot interface's repeated usage-0xCC
reports, which pass through untouched; and the NKRO interface's real
reports — typing (e/t/w, a/s/w) converted to boot format, and Pause
(byte 10, bit 0) flagged and stripped. The old gap is closed: Pause
was never captured on the boot interface, but it doesn't matter any
more — the hotkey arrives on the NKRO interface the firmware now
uses, and its real Pause report is a test.

## How it works

The code under test lives in `firmware/host/main/hid_parse.{h,c}`,
a dependency-free module extracted from `hid_devices.c`, and in
`firmware/emu/main/emu_mouse.{h,c}`, the emulator's mouse-folding
logic extracted from `emu_main.c` the same way (Dec 3, 2026). The
firmware's ESP-IDF build compiles the same files, so the tests run
the exact code that ships — there is no test-only copy. `frame.h` is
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
- The emulator's dirty-flag / retry send path (`emu_main.c`) — the
  mouse-delta folding it calls is covered (`test_emu_mouse`), but
  the TinyUSB send/retry itself is not.
- UART electrical behaviour, timing, and the Pause re-arm window
  in `switch.c` (500 ms).
- The emulator's descriptor tables vs the `frame.h` consumer bit
  order — the comment in `hid_descriptors.c` is the check today;
  verify it by inspection when either side changes.
- Anything involving a real hub or PC, or live USB enumeration.
  (The real keyboard/trackball *descriptors* are covered — see
  "Real-device fixtures" above — but no test can prove the host
  stack enumerates them or a PC enumerates the emulator.)
