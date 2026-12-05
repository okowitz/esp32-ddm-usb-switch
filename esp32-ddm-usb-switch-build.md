# DIY DDM USB Switch — ESP32 Build Spec

**Goal:** one keyboard + one mouse shared between 2 computers, switching instantly with **no USB re-enumeration** — the same trick ConnectPRO's DDM (Dynamic Device Mapping) does, but built, not bought. No software on either computer: each PC just sees a plain wired keyboard and mouse.

**Status:** real firmware exists and **builds cleanly** — `firmware/emu` and `firmware/host` (ESP-IDF v5.4.5, `esp_tinyusb` 1.7.6, `usb_host_hid`, Dec 1, 2026). **NOT tested on hardware yet** — no board has run this code; expect to iterate on HID enumeration, the UART link, and device classification on first power-on. The §5 code below is the original starter skeleton and is **superseded by `firmware/`** — see the firmware README.

**Project name (Dec 4, 2026): PivotKM** — "all the KVM, minus the V." The name goes on the carrier silkscreen and the case lid. **Decided carrier layout (Dec 4, not yet in the rev 0.3 Gerbers):** four USB-C receptacles — PWR on the back edge, HUB / PC-A / PC-B on the front edge. The HUB receptacle is new: it carries the HOST board's native USB to the keyboard/trackball hub, so the HOST board's own USB-C port goes unused like the emulators'. The button jack and LEDs move to the left side face. Bench power (Dec 4): the HOST takes power from the hub into its UART port on its own cable while the hub's upstream cable goes to the HOST's native port for data; a separate USB brick into the UART port is cleaner.

---

## 0. Before you build from scratch — someone already built this

**[aotebai/esp32-kvm-usb-mouse-keyboard-switcher](https://github.com/aotebai/esp32-kvm-usb-mouse-keyboard-switcher)** (Apache 2.0) is almost exactly this device, already finished: one ESP32-S3 + three CH9350 modules, fast switching between 2 computers, no drivers, **precompiled firmware with one-click flashing** (no ESP-IDF build needed), plus 3D-printable case files (FreeCAD + STL) in the repo.

How it differs from the 3-board design in this spec: instead of two ESP32-S3 emulator boards, it uses **CH9350 modules** — small UART↔USB-HID converter boards. One CH9350 ("Slave C") reads the real keyboard + mouse and turns them into a UART stream; the other two ("Host A" / "Host B") take UART from the ESP32-S3 and present as a keyboard + mouse to each PC. The ESP32-S3 just routes the stream to the active side and handles switching (mouse middle button, or a button on a 3-position microswitch). The CH9350s stay plugged into their PCs permanently, so — same as this spec — nothing ever re-enumerates.

Why this matters: if the goal is *having the device*, start here and skip writing firmware. If the goal is *building it yourself*, the rest of this spec is the from-scratch version.

Caveats on the repo:
- Its parts links are **Taobao**. The CH9350 modules are findable on AliExpress by searching "CH9350 module" (~$5–10 each); the ESP32-S3 board is a standard DevKitC-type board, easy anywhere.
- The whole parts list runs roughly ¥125 (~$17) before the case and shipping — meaningfully cheaper than the 3-board version below.
- It's a hobby project, not a product: no warranty, no support, and the README's English is translated. Skim the wiring diagrams (section "Wiring & Assembly") and the FAQ before ordering anything — the power section uses Schottky diodes (1N5819) to let either PC power the system, which is a detail worth copying either way.
- Its source builds against **ESP-IDF v5.5.1** specifically, if you ever want to modify the firmware instead of flashing the precompiled `.bin` files (bootloader @ 0x0, partition table @ 0x8000, `ch9350_led_switch.bin` @ 0x10000).

Related prior art that is *not* a fit: KMChris `esp32-kvm-ip` does the same HID emulation over Wi-Fi, but it needs a Python server running on one PC — dead on arrival for a work PC you can't install software on.

---

## 1. Why one ESP32 can't do it

An ESP32-S3 has a **single USB OTG peripheral on one shared PHY**. It can be a USB **host or** a USB **device**, never both at once, and it can only be one device connection. This build needs three USB roles at the same time:

| Role | What it does |
|---|---|
| USB host | Reads the real keyboard + mouse |
| USB device → PC 1 | Pretends to be a keyboard + mouse, forever |
| USB device → PC 2 | Pretends to be a keyboard + mouse, forever |

So the build is **three boards**. The key insight is that the two emulator boards stay plugged in and enumerated permanently. Switching only changes *where the keystrokes go* — nothing ever disconnects, so neither PC ever re-enumerates. That is exactly what DDM is.

## 2. Architecture

```
Real keyboard ──┐
                ├─ USB hub ── HOST board (ESP32-S3, USB host mode)
Real mouse ─────┘                 │  parses HID reports, watches for switch hotkey/button
                                  ├── UART1 ──► EMU-A (ESP32-S3, USB device) ──► PC 1
                                  └── UART2 ──► EMU-B (ESP32-S3, USB device) ──► PC 2
```

- **HOST board** — reads the real peripherals, forwards HID reports to whichever emulator is active. Holds the switch button and the status LEDs.
- **EMU-A / EMU-B** — each presents a composite HID device (keyboard + mouse + consumer control for media keys) to its PC. When inactive it just sits there answering USB polls — TinyUSB does that automatically — so the PC never sees a disconnect.
- **Switching** — button on the HOST board, or a keyboard key in the keyboard stream. The trigger key is **Pause/Break by default** (Jason's keyboard has the key) and **firmware-configurable** — the exact key is a single `#define` in the host firmware, not hard-coded. On every switch the HOST first sends an empty keyboard report + empty mouse report to the *old* side (releases all keys — this is what prevents stuck keys), then starts forwarding to the new side. (Changed Dec 1, 2026: the firmware now uses single-press Pause/Break as the hotkey — see `firmware/host/main/switch.c`. The 3.5mm corded button is the fallback trigger if the keyboard switch doesn't work as you'd like.)

## 3. Parts

| Part | Qty | Approx. cost |
|---|---|---|
| ESP32-S3-DevKitC-1 (N8R2 or similar) | 3 | ~$8 each, ~$24 |
| Powered USB 2.0 hub (for keyboard + mouse into the HOST) | 1 | ~$8 |
| USB-A to USB-C cables (PC → EMU boards) | 2 | ~$5 |
| USB-A to USB-C cable (hub → HOST board) | 1 | ~$3 |
| 3.5mm panel-mount stereo jack (for Jason's existing corded button) + 2 LEDs + 220Ω resistors, jumper wire, perfboard | 1 set | ~$5 |
| Small enclosure (optional, recommended) | 1 | ~$5–8 |
| **Total** | | **~$45–60** |

Check current listings before ordering — board prices move around. Any ESP32-S3 dev board with the native USB port broken out to GPIO19/20 works; the DevKitC-1's port labelled "USB" is the one.

## 4. Wiring

All three boards share a **common ground** — without it the UART link is garbage.

| Connection | From | To |
|---|---|---|
| UART1 (HOST → EMU-A) | HOST GPIO17 (TX) | EMU-A GPIO18 (RX) |
| UART2 (HOST → EMU-B) | HOST GPIO21 (TX) | EMU-B GPIO18 (RX) |
| Ground | HOST GND | EMU-A GND, EMU-B GND |
| Switch button (Jason's corded button, via 3.5mm jack) | HOST GPIO5 | GND (internal pull-up on) |

**Jason's button (Dec 1, 2026):** he already owns a corded button he likes, with a headphone-style 3.5mm plug on the end. The build takes a panel-mount 3.5mm stereo jack instead of a tactile button: **tip → GPIO5, sleeve → GND**. If the plug has two black rings (TRS) and the switch turns out to be wired to the ring rather than the tip, move the GPIO5 wire to the jack's ring contact. Quick check with a multimeter on continuity mode: press the button and see which plug contacts connect — that tells you which jack terminal to wire. The firmware expects a **momentary normally-open** switch (press = one switch event, release = nothing); if his button is latching (click on / click off), the firmware's edge detection needs a look before relying on it.
| LED — PC 1 active | HOST GPIO10 via 220Ω | GND |
| LED — PC 2 active | HOST GPIO11 via 220Ω | GND |

Pin numbers are suggestions — the S3's GPIO matrix lets UART land on almost any pin. Avoid GPIO0, 3, 45, 46 (strapping pins), GPIO19/20 (USB D+/D−), and whatever your board uses for flash/PSRAM. Keep UART0 free for logs.

**Power:** each EMU board is powered from the PC it's plugged into (VBUS). The HOST board needs its own 5 V — a USB-C power brick into its power port, or a second cable from a PC. Note the S3 gotcha: the USB-OTG peripheral and the USB-Serial-JTAG port share one PHY, so while the HOST board is running in host mode you lose the USB serial console — flash first, then run, and debug over UART0 pins if you need to.

## 5. Firmware

**The real firmware lives in `firmware/`** (`emu/` — one firmware for both emulator boards; `host/` — the host board) and **builds cleanly** under ESP-IDF v5.4.5. The code below is the original starter skeleton — it is superseded by `firmware/` and kept here only as the design reference it started from. Do not flash the skeleton; build `firmware/` instead (see `firmware/README.md`).

**Stack:** ESP-IDF v5.4+, `esp_tinyusb` component for the emulators, ESP-IDF USB Host Library + HID host class for the HOST board. (Arduino core is fine for the emulator side — `USBHIDKeyboard`/`USBHIDMouse` — but the host side has no stable Arduino API, so ESP-IDF for the HOST board is the sane choice. Use ESP-IDF for all three and keep one toolchain.)

### 5.1 Emulator boards (one per PC)

Composite HID device: keyboard + mouse + consumer control (media keys). It enumerates once at power-on and never disconnects.

Skeleton (ESP-IDF + `esp_tinyusb`, `tusb_hid` example as the starting point):

```c
// Emulator: receive framed HID reports on UART, forward them to the PC.
// UART frame: [0xAA] [type] [len] [payload...] [checksum]
//   type 0x01 = keyboard (8-byte boot report), 0x02 = mouse, 0x03 = release-all
//   type 0x04 = consumer/media keys (2-byte bitmap, see §5.3)

static uint8_t kbd_report[8] = {0};   // modifier, reserved, 6 keycodes
static uint8_t mouse_report[5] = {0}; // buttons, dx, dy, wheel, (pan)
static uint8_t consumer_report[2] = {0}; // media keys bitmap, see §5.3

void app_main(void) {
    uart_init_link();          // 1 Mbps, 8N1, RX on GPIO18
    tinyusb_init_device();     // composite HID: keyboard + mouse + consumer
    for (;;) {
        hid_frame_t f;
        if (uart_read_frame(&f)) {
            switch (f.type) {
            case 0x01: memcpy(kbd_report, f.payload, 8);
                       tud_hid_n_report(ITF_KEYBOARD, 0, kbd_report, 8);
                       break;
            case 0x02: memcpy(mouse_report, f.payload, 5);
                       tud_hid_n_report(ITF_MOUSE, 0, mouse_report, 5);
                       break;
            case 0x03: memset(kbd_report, 0, 8); memset(mouse_report, 0, 5);
                       memset(consumer_report, 0, 2);
                       tud_hid_n_report(ITF_KEYBOARD, 0, kbd_report, 8);
                       tud_hid_n_report(ITF_MOUSE, 0, mouse_report, 5);
                       tud_hid_n_report(ITF_CONSUMER, 0, consumer_report, 2);
                       break;
            case 0x04: memcpy(consumer_report, f.payload, 2);
                       tud_hid_n_report(ITF_CONSUMER, 0, consumer_report, 2);
                       break;
            }
        }
    }
}
```

Descriptors to define: a composite device with three HID interfaces. Keyboard interface must be boot-protocol compatible (so BIOS/UEFI and every OS accept it without drivers). The consumer-control interface carries the media keys — full detail in §5.3.

### 5.2 HOST board

```c
// Host: USB host + HID host class. Claim keyboard + mouse interfaces,
// parse boot-protocol reports, forward them over UART to the active side.

static int active_side = 0; // 0 = PC1, 1 = PC2

void hid_report_cb(hid_host_device_handle_t dev, const uint8_t *report, int len) {
    if (is_keyboard(dev)) {
        if (detect_switch_hotkey(report)) { switch_side(); return; }
        uart_send_frame(active_side, 0x01, report, 8);
    } else if (is_mouse(dev)) {
        uart_send_frame(active_side, 0x02, report, len);
    } else if (is_consumer(dev)) {
        uart_send_frame(active_side, 0x04, report, 2); // media keys, see §5.3
    }
}

void switch_side(void) {
    // Release everything on the old side FIRST — no stuck keys.
    uart_send_frame(active_side, 0x03, NULL, 0);
    active_side = !active_side;
    update_leds(active_side);
}
```

Details that matter:

- **Claim the boot interface.** Most keyboards (including QMK boards) expose a boot-protocol keyboard interface alongside their full NKRO one. Claim the boot interface and parse the standard 8-byte report: byte 0 modifiers, byte 1 reserved, bytes 2–7 keycodes. That covers every normal keyboard.
- **Claim the NKRO interface too, when one exists.** Some keyboards send normal keys ONLY on their NKRO bitmap interface and leave the boot interface silent — the Corsair K70R does exactly this (proven Dec 3, 2026 from `hidraw` captures: 8 seconds of typing + Pause produced 50 reports on the NKRO interface and zero on the boot one). Claim the NKRO interface as well and convert its bitmap into the standard 8-byte boot-format report before forwarding: modifiers copied, pressed usages collected in ascending order into the six key slots, more than six keys at once = ErrorRollOver (0x01 in all six slots), Pause/Break flagged as the hotkey and stripped. Do NOT send a SET_PROTOCOL(BOOT) request to an NKRO interface — leave it on report protocol. Claiming both interfaces is safe: duplicate press/release reports are idempotent, and a Pause reported twice is swallowed by the 500 ms re-arm in `switch.c`. (As built Dec 3, 2026: `hid_nkro_convert` in `hid_parse.{h,c}`, driven by the NKRO layout parsed from the interface's own descriptor; 61 tests.)
- **Claim the consumer interface too.** Media keys do NOT travel on the keyboard interface — they live on a separate HID interface (Usage Page 0x0C, Consumer). Most keyboards with media keys expose one. Claim it alongside the boot keyboard interface and forward its reports as frame type 0x04 (see §5.3). If your keyboard sends media keys on a vendor-proprietary interface instead, the generic parser won't see them — test with your actual board. (As built Dec 2, 2026: the host parses the consumer interface's report descriptor and maps the report into the emulator's bitmap — array-form usage values and positional bitmaps both work; raw bytes are never forwarded.)
- **Mouse report** is buttons + X/Y + wheel (4–5 bytes depending on the device). (As built Dec 2, 2026: the host parses the mouse's report descriptor for the X/Y/Wheel/AC Pan bit offsets and sizes, normalises 12- and 16-bit deltas to 8-bit values clamped to [-127, 127], and forwards the fixed 5-byte report. The emulator never drops a report: dirty flags + delta accumulation retry until the endpoint is ready, so a key-up or release-all can't be lost to a busy endpoint.)
- **Hub:** the HOST board's USB port goes to a hub, keyboard + mouse into the hub. A hub plus two HID devices fits comfortably in the S3's host-channel budget. (The S3 host is Full-Speed, 12 Mbps — plenty for HID, which is tiny traffic.)
- **Polling rate / latency:** a 1000 Hz gaming mouse reports every 1 ms; the S3 host can poll that fast, and UART at 1 Mbps moves an 8-byte report in well under 0.2 ms. The emulator's endpoint intervals set the rest: keyboard 1 ms and mouse 1 ms (consumer/media keys 10 ms — no latency need there), so a keypress reaches the PC in ~2 ms total and the mouse in ~1–2 ms, the same as a device plugged in directly. (Changed Dec 3, 2026: the keyboard interval was 10 ms, which would have added ~5 ms average / 10 ms worst-case to every key; Jason asked for 1 ms.) The flattening is in *features*, not speed.
- **Switch hotkey:** the trigger is a single keyboard key, **Pause/Break by default** (Jason's keyboard has the key), and **firmware-configurable** — change one `#define` in the host firmware (`switch.c`) to pick a different key; do not hard-code it. (Changed Dec 1, 2026: the firmware now implements this — single-press Pause/Break, HID usage 0x48, swallowed so it never reaches either PC. Some keyboards report Pause press-only with no clean key-up; the check re-arms after 500 ms as well as on release.) The physical button is the fallback trigger — try the keyboard switch first, pivot to the button if it doesn't work as you'd like.
- **Lock keys (Caps/Num/Scroll) are mirrored to both sides (added Dec 4, 2026, Jason).** Caps Lock, Num Lock and Scroll Lock are toggles, and each PC keeps its own lock state — without mirroring, Caps could be ON on PC-A and OFF on PC-B, and the keyboard LED (which follows the active side) would lie about the other side. When the HOST sees a lock-key usage (Caps 0x39, Num 0x53, Scroll 0x47) in the converted 8-byte boot report, it forwards that report to BOTH emulators, press and release alike, so both PCs toggle once each. Only the three lock keys are mirrored — normal keys never go to the inactive side. The LED feedback path already exists per side (`s_led_state[2]`, `FRAME_LED` upstream from each EMU), so both sides' remembered states stay in sync and the physical keyboard LED follows the active side. Caveat: if the inactive PC is off or asleep its EMU can't deliver the toggle, so the states can drift; the stronger fix (not yet built) is reconcile-on-switch — compare `s_led_state[0]` vs `s_led_state[1]` when switching and synthesize lock presses to the newly active side until they match. (As built Dec 4, 2026: `hid_report_has_lock_key` in `hid_parse.{h,c}` checks the converted report's six key slots; `handle_keyboard` mirrors via an immediate write under the TX mutex (`tx_write_locked`) — not the queue, because the TX task drops queued frames for the inactive side; 10 new tests, 83 total.)

### 5.3 Media keys (consumer control) — included, not optional

Media keys (play/pause, volume, mute, track skip) are **not** part of the keyboard report. They travel on a separate HID interface using Usage Page `0x0C` (Consumer). The build handles them end to end: the HOST claims the keyboard's consumer interface, the emulators present a consumer interface to each PC, and a fourth UART frame type carries the reports between them.

**Usages and the 2-byte report.** The consumer report is a 16-bit bitmap. Bit order follows the order the usages are listed in the descriptor — so the descriptor and the firmware must agree. Recommended order (bits 7–15 reserved, always 0):

| Bit | Usage | HID usage ID |
|---|---|---|
| 0 | Mute | 0xE2 |
| 1 | Volume Up | 0xE9 |
| 2 | Volume Down | 0xEA |
| 3 | Play / Pause | 0xCD |
| 4 | Stop | 0xB7 |
| 5 | Next Track | 0xB5 |
| 6 | Previous Track | 0xB6 |

**Emulator descriptor (third HID interface).** Usage Page `0x0C`, Usage `0x01` (Consumer Control), Collection (Application), then the usage list above in order, Logical Minimum 0 / Maximum 1, Report Size 1, Report Count 16, Input (Data, Variable, Absolute). No report IDs anywhere in the emulator's descriptors — that keeps `tud_hid_n_report(ITF_CONSUMER, 0, report, 2)` correct as written in §5.1.

**Press and release.** Media keys are momentary: when a key goes down, forward the bitmap with its bit set; when it comes up, forward `0x0000`. If the release frame is lost, the volume keeps changing or the track keeps skipping — so the release-all frame (type `0x03`) also clears the consumer report on the old side when switching, as in §5.1.

**Host side parsing.** Claim the consumer interface on the real keyboard alongside the boot keyboard interface. Its input report is normally 2 bytes; if it arrives as 3 bytes with a leading report-ID byte, strip byte 0. (As built Dec 2, 2026: the host parses the interface's report descriptor to learn the report's form, then maps it into the emulator's bitmap — if the keyboard sends an array of usage values (the common case, e.g. 0x00E9 for Volume Up), each value is mapped to its bit; if it sends a positional bitmap, each listed usage's bit is read at its own offset. An all-zero report maps to `0x0000`, which is the key release. Raw bytes are never forwarded, because almost no keyboard uses the emulator's exact bit order.) Forward every mapped report as frame type `0x04` — including the all-zero release report. Test with your actual keyboard: a few gaming boards and wireless dongles send media keys on a vendor-proprietary interface the generic parser won't recognise, and that's the one case where media keys would silently not work.

**Link integrity.** UART frames use a CRC-8 checksum (poly 0x07) and the parser rejects unknown frame types immediately, so a stray sync byte in noise can't stall the parser. The host also defers keyboard LED updates to a worker task (a synchronous USB control transfer must never stall the switch path), and closes each HID interface handle on disconnect so a replugged hub re-enumerates.

### 5.4 Native unit tests (added Dec 3, 2026)

The host's pure logic — UART frame protocol, descriptor parsing, report conversion — lives in `firmware/host/main/hid_parse.{h,c}`, a dependency-free module, and is tested on the development machine with Unity (`tests/`, CMake + `ctest`). Run: `cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir tests/build`. CI runs the same commands on every push (`test` job in `.github/workflows/build.yml`). 73 tests across four suites (`test_frame`, `test_hid_parse`, `test_convert`, `test_emu_mouse`), plus a seeded fuzz driver (`fuzz_driver`, 50,000 fixed-seed iterations feeding random and mutated inputs into the frame parser and the HID parser/converters), all passing locally and clean under AddressSanitizer + UBSan. The emulator's mouse-delta folding was extracted into its own dependency-free module `firmware/emu/main/emu_mouse.{h,c}` (same split as `hid_parse`) and is covered by `test_emu_mouse`.

The tests already caught one real bug: report-ID detection checked for a Main item instead of a Global item, so it matched every Input item and would have stripped the first byte of every report. The fuzz driver (added Dec 3, 2026) found no bugs: 200,000 iterations across four seeds, ~16,000 frames parsed, 75,000 layouts parsed, 25,000 exact round-trips, zero failures. Real-device fixtures (added Dec 3, 2026): the exact descriptors captured from Jason's Corsair K70R keyboard and CST Laser Trackball via `usbhid-dump` — the K70 presents three interfaces (boot keyboard, media-key array, NKRO bitmap; the HOST claims the NKRO one and converts its reports to boot format, because the K70's boot interface is silent for normal keys), the trackball is 5 buttons + 8-bit X/Y/wheel with no report ID on any interface. Live `usbhid-dump -e stream` reports from both devices are pinned down as converter tests too (trackball buttons/rolls/wheel, K70 media keys, boot usage-0xCC pass-through, NKRO typing and Pause reports converted to boot format). Still bench-only: USB enumeration, the TinyUSB send path, and UART electrical behaviour.

## 6. Bring-up order (don't debug everything at once)

1. **Emulator alone:** flash one EMU board, plug it into a PC, confirm it shows up as a keyboard + mouse (Device Manager / `lsusb`). Send it a test report over UART from your PC and watch a keystroke land.
2. **Host parsing:** flash the HOST board, plug the real keyboard + mouse in through the hub, and log parsed reports over UART0. Confirm keys and mouse movement decode correctly.
3. **End to end, one side:** HOST → EMU-A → PC 1. Type and move the mouse; it should feel identical to a direct connection.
4. **Add the second side + switching.** Test the stuck-key case specifically: hold a key, hit the switch button, confirm nothing sticks on either side.
5. **Soak test:** swap back and forth all day. That's the actual acceptance test for this project.

## 7. Honest limitations

- **It flattens fancy peripherals.** NKRO, per-key RGB control, 8000 Hz polling, mouse DPI buttons — all gone. What the PCs see is a standard boot keyboard + standard mouse. For typing and normal mousing that's invisible; for a gaming mouse it isn't. **Media keys are the exception — they're fully supported (§5.3),** via the consumer-control interface, as long as your keyboard exposes them on a standard consumer interface rather than a proprietary one.
- **Wireless dongles** usually present as standard composite HID and work, but cheap or odd dongles can expose interfaces the parser doesn't expect. Test yours.
- **It's a weekend project, not an evening one.** The emulator is the easy half; the host-side HID parsing and the switch logic are where the debugging lives.
- **Your work PC sees a generic wired keyboard and mouse.** That's the point — no driver, no software, nothing to install. It looks exactly like plugging in a normal keyboard.
- **No video.** This is keyboard + mouse only, which is what you asked for. If you ever want the monitor to follow, that's a different build.

## 8. The buy-it-instead number

For reference: ConnectPRO UD-12+ (DDM, same no-re-enumeration trick, hardware) is **$192.91** switch-only, **$226.02** with the 6-ft cable kit, in stock direct from ConnectPRO. Its video port goes unused. So the DIY build saves roughly $140–180 and is a fun project; the ConnectPRO is the zero-effort answer.

## 9. Simpler variant (if 3 boards feels like too many)

Two boards + one chip: make EMU-A do double duty by adding a MAX3421E USB host controller breakout (SPI) to it, so it reads the real keyboard/mouse *and* emulates a device to PC 1 on its native USB. EMU-B stays a plain emulator. Saves one board, costs one breakout (~$10) and a library port (USB_Host_Shield_2.0). Only worth it if you enjoy that kind of puzzle — the 3-board version is easier to debug.

## 10. Future: on-device settings portal (post-bench-build — NOT in the current board)

Ideas captured Dec 1, 2026 (voice call). **Gate: none of this gets built until the jumper-wire bench build proves switching works.** The current carrier (rev 0.3, Gerbers done) does not have any of it; the jumper below is a board-revision change.

**The portal itself.** The HOST board runs a Wi-Fi access point (SSID e.g. `DDM-Switch`) and serves a small settings page. Your phone connects directly to that network — no home Wi-Fi, no internet, no software on either PC. The PCs still just see a plain keyboard and mouse.

**Settings on the page:**
- Change the switch hotkey (currently single-press Pause/Break).
- Default PC on power-up (PC1 or PC2).
- Button hold time (how long the 3.5 mm button must be held to switch).
- Media-key mappings.
- **Media-key binding (added Dec 3, 2026, Jason):** which PC the media keys control — follow the active PC (current behaviour), or pinned to PC1, or pinned to PC2. The use case is music playing on one PC while you work on the other: the media keys keep controlling the music without switching sides. Implementation is a host-side routing choice only — the consumer report goes to the pinned side instead of `switch_get_active()`; the emulators need no change, and the switch release-all still clears the old side's consumer state as today.
- **Media-key config & detection (added Dec 4, 2026, Jason):** a portal section for the media keys. Detection: show what the HOST actually sees — whether a consumer interface was found on the keyboard, which usages it emits, and a live "press a media key now" test that displays the last received usage code + name and which PC it was routed to (a diagnostic for keyboards like the K70, whose media keys live on a separate interface). Config: per-key enable/disable and remapping (incoming usage → outgoing consumer bit, or blocked), alongside the binding above. Host-side only — the emulator's consumer descriptor stays fixed; the HOST translates before forwarding. Extends the existing media-key HID debug view below.
- **Hardware setup wizard (added Dec 4, 2026, Jason):** a guided first-run flow on the portal for adding hardware. Steps: (1) plug in the keyboard/trackball — the HOST enumerates it and reports what it found (interfaces, boot vs NKRO, consumer present or not); (2) detection test — press keys, move the trackball, press media keys, and the wizard confirms each input path is actually live (e.g. it would have caught the K70's silent boot interface and picked the NKRO path instead); (3) auto-assign a working config from what was detected — converter choice, polling, media-key routing, hotkey (verify Pause actually arrives; fall back to the button if it doesn't) — and save it as a per-device profile keyed by VID:PID + interface layout, so re-plugging the same hardware restores it. An unknown device gets the generic boot profile plus a prompt to run the detection test.
- **HOST flashes the EMUs (added Dec 4, 2026, Jason):** the HOST updates the emulator boards, so only the HOST ever needs a cable from the PC. Two routes: (a) OTA over the existing runtime UART links — the HOST sends the new app image over UART1, the EMU writes it to its OTA partition with `esp_ota_write` and reboots into it; ESP-IDF's two-slot OTA + rollback means a bad flash falls back instead of bricking the board; no new wiring. (b) `esp-serial-flasher` (Espressif's component, supports ESP32-S3 targets over UART) — the HOST drives each EMU's EN + GPIO0 into download mode and flashes bootloader/partition/app over the EMU's UART0; needs carrier routing from HOST GPIOs to the per-board programming headers, and care around the DevKit's USB bridge sharing UART0. Route (a) is the better fit. The HOST gets new binaries via the portal (Wi-Fi upload from the phone) and stores them in its own flash, so a buyer never needs ESP-IDF or a USB cable after first setup; the HOST's own first flash is still manual, and its later updates come over Wi-Fi OTA. The per-board programming headers stay as the manual fallback.

**Status page:** which computer is active, current hotkey, uptime.

**Logging / debug:**
- Switch count and how frequently you switch.
- Error log for device/logging issues.
- Debug view: when you press a media key, show the exact HID code being sent, so you can verify it's in the right format.

**Password protection.** Simple single password, set the first time you connect to the switch's network. It remembers you're logged in for that session, so no constant re-logins — just enough to stop a random passer-by from opening the settings page.

**Hardware kill-switch for the portal (jumper).** A 2-pin jumper header on the carrier, read by the HOST at boot: jumper fitted = portal AP enabled, jumper removed = portal off, normal switching only. Proposed: HOST GPIO4 (free, non-strapping — confirm against the DevKit pinout when implementing), internal pull-up, jumper to GND = enabled. Default (no jumper) is portal OFF, so the AP can never come up unless you deliberately fit it. This is the belt-and-braces companion to the password: even if someone knows the password, the portal only exists when the jumper is in.

## 11. Future: modular expansion — stackable satellites (post-bench-build)

Idea captured Dec 1, 2026 (voice call). **Deferred: talk about it once the 2-PC build is done and working.**

- One host brain plus stackable satellite boards, one satellite per computer — so the switch can grow from 2 PCs to 3 or more without redesigning the whole thing.
- A different hotkey selects each satellite / PC.
- Satellites daisy-chain over a simple internal bus.
- Stays true to the hardware-only idea: no software on any PC.
