# Firmware — DIY DDM USB keyboard/mouse switch

Two ESP-IDF projects. `emu/` is flashed identically onto both emulator
boards; `host/` runs on the host board. See the build spec
(`esp32-ddm-usb-switch-build.md`, repo root) for the architecture, pins,
and UART frame protocol. The spec's §5 is a starter skeleton; **this
directory is the real firmware and supersedes it**.

## Build status

- **Builds cleanly.** Both projects compile under ESP-IDF v5.4.5
  (Dec 1, 2026): `emu/` → `emu.bin` (0x39c40 bytes),
  `host/` → `host.bin` (0x43f80 bytes). Managed components resolved
  by the component manager: `espressif/esp_tinyusb` 1.7.6 (+
  `espressif/tinyusb` 0.21.0) for `emu/`, `espressif/usb_host_hid`
  for `host/`. Fixes made to get there: the `idf_component.yml`
  manifests must live in `main/` (not the project root — the
  component manager only reads manifests from component directories),
  `CONFIG_TINYUSB_HID_COUNT=3` (the `TINYUSB_HID_ENABLED` boolean no
  longer exists in esp_tinyusb 1.7.x), the 7-argument
  `TUD_HID_DESCRIPTOR` form (TinyUSB 0.21), and the `usb/hid_host.h`
  include path plus the `hid_host_get_report_descriptor` /
  `hid_host_device_get_raw_input_report_data` API names on the host
  side.
- **NOT tested on hardware.** No board has run this code yet. The first
  power-on is untested: expect to iterate on HID enumeration, the UART
  link, and the host's device classification. Treat this as a first
  draft that compiles, not as proven firmware.

## Prerequisites

- ESP-IDF v5.4 (or later v5.x) with the ESP32-S3 toolchain installed.
- `idf.py` on your PATH (source `~/esp-idf/export.sh` first).

## Build

```sh
cd emu
idf.py set-target esp32s3
idf.py build

cd ../host
idf.py set-target esp32s3
idf.py build
```

## Flash

Flash each board through its **UART port** (`idf.py -p /dev/ttyUSB0 flash`),
not the OTG port:

- **Emulator boards** (two of them, same firmware): the OTG port is the
  runtime USB device port the PC sees. Flash via the UART port, then
  plug the OTG port into the PC.
- **Host board**: flash via the UART port. While the host is in USB host
  mode the USB-Serial-JTAG console is unavailable (both share one
  internal PHY), so logs go to UART0 (GPIO43 TX / GPIO44 RX) — use a
  USB-TTL adapter there if you want `idf.py monitor` output.

```sh
cd emu
idf.py -p /dev/ttyUSB0 flash   # flash both emulator boards, one at a time

cd ../host
idf.py -p /dev/ttyUSB0 flash   # flash the host board
```

## How it works

- **Emulator (`emu/`)**: presents a composite USB HID device — boot
  keyboard, mouse, consumer control (media keys) — to its PC and stays
  enumerated forever. It receives HID reports as framed packets over
  UART1 (RX GPIO18, TX GPIO16, 1 Mbps) from the host board and forwards
  them to the PC. When inactive it simply answers USB polls; the PC
  never sees a disconnect, so nothing re-enumerates.
- **Host (`host/`)**: claims the real keyboard's boot interface, the
  mouse interface, and the consumer (media-key) interface over USB host
  mode (through a hub), and forwards reports over UART1 to EMU-A and
  UART2 to EMU-B. Only the active side gets reports.
- **Switching**: button on GPIO5 (active low, internal pull-up) or a
  single press of Pause/Break (HID usage 0x48) in the keyboard stream.
  Pause never reaches either PC: the triggering report is swallowed and
  the key is stripped from any other forwarded report. Some keyboards
  report Pause press-only with no clean key-up, so the check re-arms
  after 500 ms as well as on release. On every switch the old side gets
  a release-all frame first, queued frames for the old side are
  dropped, and the status LEDs (GPIO10 = PC1, GPIO11 = PC2) follow.
- **Keyboard LEDs**: the active PC's Caps/Num/Scroll LED state comes
  back from the emulator over UART; the host applies it to the real
  keyboard with a HID output report, and remembers the state per side
  so switching restores it.
- **Media keys**: the consumer-control interface is a separate HID
  interface on the emulator (usage page 0x0C). The host claims the real
  keyboard's consumer interface too, so volume/mute/play keys forward
  like any other key.

## UART frame protocol

`[0xAA][type][len][payload...][checksum]`, checksum = XOR of type, len,
and every payload byte.

| Type | Payload | Meaning |
| ---- | ------- | ------- |
| 0x01 | 8 bytes | Keyboard boot report |
| 0x02 | 5 bytes | Mouse report (buttons, dx, dy, wheel, pan) |
| 0x03 | — | Release-all (clear keyboard + mouse + consumer) |
| 0x04 | 2 bytes | Consumer-control bitmap (media keys) |
| 0x05 | 1 byte | LED state, emulator → host |

Consumer bitmap bit order (must match the descriptor's usage list):
bit0 Mute, bit1 Volume Up, bit2 Volume Down, bit3 Play/Pause,
bit4 Stop, bit5 Next, bit6 Previous, bits 7–15 zero.

## Pins

| Signal | Host board | Emulator board |
| ------ | ---------- | -------------- |
| UART1 TX | GPIO17 → EMU-A RX GPIO18 | RX GPIO18 |
| UART2 TX | GPIO21 → EMU-B RX GPIO18 | — |
| UART TX (emu → host) | RX GPIO16 / RX GPIO15 | TX GPIO16 |
| Button | GPIO5 (pull-up) | — |
| LED PC1 / PC2 | GPIO10 / GPIO11 | — |
| Logs | UART0 GPIO43/44 | UART0 GPIO43/44 |

Common ground between all three boards. UART at 1 Mbps, 8N1.

## Layout

```
firmware/
  README.md
  emu/                 # emulator project (one firmware, two boards)
    CMakeLists.txt
    idf_component.yml  # espressif/esp_tinyusb
    sdkconfig.defaults
    main/
      emu_main.c       # app_main, UART RX task, report forwarding
      frame.h          # shared UART frame protocol
      hid_descriptors.h / .c   # composite config + report descriptors
      uart_link.h / .c # UART1 link to the host board
  host/                # host project
    CMakeLists.txt
    idf_component.yml  # espressif/usb_host_hid
    sdkconfig.defaults
    main/
      host_main.c      # app_main, USB host lib task, UART RX tasks
      frame.h          # shared UART frame protocol (same as emu's)
      hid_devices.h / .c  # claimed device table, classification, LED state
      switch.h / .c    # active side, button, Pause/Break hotkey, LEDs
      tx.h / .c        # framed UART TX queue + task
      uart_link.h / .c # UART1/UART2 links to the emulators
```
