# OEPL hub: ESP32-C6 Wi-Fi radios + Home Assistant addon

Project writeup, plan and working notes, for agents and developers. Started 16 Nov 2026. The user-facing intro is
`README.md` in the repo root.

## Current state and how to continue (handoff, 10 Dec 2026)

**Running now on real hardware:**
- **Hub 1** `oepl-hub-e7f4`, MAC `98:88:e0:70:e7:f4`, `192.168.50.133`, auto channel **26** (C6, Wi-Fi).
- **Hub 2** `oepl-hub-ec9c`, MAC `98:88:e0:72:ec:9c`, `192.168.50.109`, channel **25** (C6, Wi-Fi).
- **Hub 3** `oepl-hub-fb98`, the user's **Mini-AP v3** (ESP32-S3 + C6), `192.168.50.205` (the address the stock AP
  had: it *is* that board, now reflashed), radio MAC `404CCAFFFE421258`, channel 25. S3 runs `firmware/s3-bridge/`,
  C6 runs the fork's UART build (`hub-uart.bin`, fork `308c75f`). Added to the addon by the user, reported working.
  Stock firmware of both chips: `~/miniap-v3-backup/` on the dev PC (not in git), with `RESTORE.txt`.
- **Addon** 0.10.8 in git (the user installs updates themselves; check which version runs before assuming).
  It's the only client of all three hubs (**a hub takes one TCP client**; don't run `hubtool` against a hub while
  the addon runs). The stock AP's HA integration entry is disabled; the integration points at the addon.
- **Tags:** see the list from 18 Nov below; the user's own tags run their own firmware build (version 43 / 0x2b).

**Done 10 Dec** (details under "Ready-made two-chip option" in Hardware, and `addon/CHANGELOG.md`):
- Addon 0.10.3: HA showed "no image" for tags with a static image. The integration only fetches
  `/current/<MAC>.raw` after a `reports xfer complete` log line, so after an HA/addon restart static tags stayed empty.
  The addon now sends that line per tag ~10 s after a websocket client connects ("image resync"), and writes the
  raw file atomically before the log line.
- Addon 0.10.4: tag settings dialog lists every official tag firmware with **Force install** (download + MD5 check).
  Official versions are 0x29; the user's tags are 0x2b, so forcing would downgrade. 0x94 has no official firmware.
- **Mini-AP v3 as a hub:** S3 bridge firmware (TCP ⇄ C6 UART, follows the 2 Mbaud switch, reuses the stock AP's
  Wi-Fi login from NVS, mDNS `_oepl-hub._tcp` with TXT `model`/`fw`, Improv on UART0), status page on the ST7789
  screen, HTTP on port 80: `GET /` status JSON, `POST /update/s3` (OTA with rollback), `POST /update/c6` (flashes
  the C6 through its UART0). All tested on the board.
- Addon 0.10.5/0.10.6: hub model on the Hubs tab (from the bridge's `GET /`), **Update S3 / Update C6** buttons.

**Open / next ideas** (nothing in progress; ask the user what's next):
1. Publish bridge builds (`oepl_s3_bridge.bin`, `hub-uart.bin`) in CI like the C6 hub builds, add the Mini-AP to the
   browser installer, and let the addon fetch the newest build instead of a file picker.
2. Bridge: the HTTP update endpoints have no authentication (LAN only). Consider a token from the addon.
3. Bridge: RGB LED (GPIO48) unused; CC1101 sub-GHz module on the C6 untested with our build.
4. Remove the local `addon/tagtypes/94.json`: upstream merged it (identical, checked 10 Dec). The user was asked
   but didn't answer; the HA integration should now draw on 0x94 tags. Untested.
5. Older items, still open: the 0.9.0 price chart on the real tag unconfirmed; the one host link drop on a
   charger (cause unknown); faster failover (same channel / tag roaming); max sleep and quiet hours never seen on a
   real tag; plan step 8 (easy install) and step 9.

**Done 16–18 Nov** (details under the plan steps below): steps 1, 3, 5 and 6 checked on real boards.
- Firmware fixes on the fork: ROM printf off USB, Wi-Fi/802.15.4 coex enabled, coex boost only around block bursts,
  Wi-Fi power save off, 1 s event-ACK wait over Wi-Fi, Improv scan while reconnecting, diag RPC `0xFE`.
- Wi-Fi: 50/50 pushes over USB power, 49/50 on a charger (one host link drop, cause unknown; the host now
  reconnects). Roaming between hubs on different channels works but takes about 16 min (tag firmware; we can't
  change it).
- Addon 0.6–0.9: per-transport ACK timeouts, test image per tag (`/api/test_image`), duplicate-image skip,
  full-size preview, electricity price chart (port of the stock dayahead content, reading HA through the
  Supervisor), version in `/sysinfo`.

**User preferences:** short answers, one step at a time. Wants a realistic user experience with as few manual
"fixes" as possible. For firmware: build and test locally, and push only when it works.

**Environment notes:**
- **ESP-IDF:** `export IDF_TOOLS_PATH=$PWD/toolchain/.espressif; . toolchain/esp-idf/export.sh`, then
  `bash ../../../firmware/build.sh` in `upstream/ARM_Tag_FW/OpenEPaperLink_esp32_C6_AP`. `toolchain/` and
  `upstream/` (the fork clone, remote `upstream` = the official repo) are git-ignored.
- **Network:** the dev PC is `192.168.0.3`. HA reaches it, and HA's requests come from `192.168.0.80`.
  `192.168.50.205` was the stock AP and is now the Mini-AP hub.
- **S3 bridge:** `cd firmware/s3-bridge; idf.py build` (needs `install.sh esp32s3` once in the toolchain). Update
  over Wi-Fi: `curl --data-binary @build/oepl_s3_bridge.bin http://HOST/update/s3`, C6: `--data-binary
  @hub-uart.bin .../update/c6` (or the addon's Hubs tab). By cable: S3 port = CH340 `/dev/ttyUSB0`, C6 port =
  its own USB-C `/dev/ttyACM0`. Screen font: `python3 gen_font.py DejaVuSansMono.ttf > main/font.h`.
- **HA:** the addon now runs for real in the user's HA, with the stock AP entry disabled. Don't change HA yourself;
  ask the user. The addon reads HA states only through the Supervisor (`homeassistant_api`; the token is read from
  `/run/s6/container_environment/SUPERVISOR_TOKEN`).
- **Local addon test:** `HA_URL=… HA_TOKEN=… PYTHONPATH=addon python3 -m oeplhub.server --data DIR --hub
  127.0.0.1:PORT@CH --tagtypes addon/tagtypes --port 18081`, with `hubtool.py fakehub --hw 0x12` and a small fake HA
  (`/api/states`). Panel checks: headless Chromium through CDP (aiohttp websocket).
- **Hub log without a UART adapter:** a throwaway build with `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`,
  `CONFIG_OEPL_IMPROV_SERIAL=n` in its own `-B` dir. Reset the board with `esptool.py --after hard_reset chip_id`; a
  DTR/RTS toggle from pyserial lands it in download mode.
- **Improv by hand:** `/tmp/opencode/improv.py` is gone with the session. It's a small script that writes `IMPROV`
  packets (state 2, info 3, scan 4, diag 0xFE) to `/dev/ttyACM0` (see `main/improv.c`).
- **Gotcha:** `pkill -f`/`pgrep -f` with a pattern that also appears in your own shell command kills that shell.
  Use `tests/stop_fakes.sh` (anchored pattern), or a bracket trick like `pkill -f "hubtool.py monito[r]"`.
- **Gotcha:** sourcing ESP-IDF's `export.sh` switches `python3` to its venv (no Pillow). Run hubtool with the system
  Python.
- **Python:** Pillow and aiohttp are installed on the dev PC (Python 3.14). `gh` is logged in as ScuttleSE.

## Goal

Replace the OpenEPaperLink (OEPL) access point with:

1. One or more **hubs**. Each hub is a single **ESP32-C6** running the stock OEPL C6 radio firmware. The only change
   is that its host link goes over TCP on Wi-Fi instead of UART.
2. A **Home Assistant addon** that does everything the AP's ESP32-S3 "brain" does today: tag database,
   image encoding, data and block serving, web UI and API.

Constraints:
- **Tags stay on stock OEPL firmware.** Over the air, a hub must look exactly like a normal OEPL AP radio.
- **Several hubs for coverage.** One addon owns all hubs and keeps one tag database.
- The hub firmware change should be clean enough to offer upstream as a build option.

## Background: how a stock OEPL AP works

Upstream: https://github.com/OpenEPaperLink/OpenEPaperLink (last checked at `8395ac8`, master).

```
tags ──802.15.4── radio chip (C6/H2) ──UART── ESP32-S3 (the "AP": logic, web UI, ~18k lines C++)
```

- **Radio firmware:** `ARM_Tag_FW/OpenEPaperLink_esp32_C6_AP/` (ESP-IDF, about 3,300 lines in `main/`).
  Prebuilt in `binaries/ESP32-C6/` (bootloader @0x0, partitions @0x8000, app @0x10000; 4 MB flash).
- **S3 firmware:** `ESP32_AP-Flasher/`. The parts our addon must re-implement:
  - `src/serialap.cpp`, `src/v2transport.cpp`: the radio link
  - `src/newproto.cpp`, `src/pendingupload.cpp`: pending data, block serving, check-in handling
  - `src/tag_db.cpp`: tag database
  - `src/makeimage.cpp`, `src/g5/`: image encoding (and G5 compression)
  - `src/web.cpp`: the HTTP and websocket API that the HA integration and web UI use
  - `src/contentmanager.cpp`: built-in content (weather, calendar, …). Low priority, since HA provides images.
- **Tag types:** `resources/tagtypes/*.json` (resolution, colours, bpp, layout per hwid).
- **Repo helpers worth reading:** `miscellaneous/ap-tool/aptool.py` drives an AP over its web API,
  `miscellaneous/virtual_tags/`.

### The radio link (protocol v2): the important part

Defined in **`oepl-radio-v2.h`** (shared header, about 360 lines, well commented).
Radio side: `main/v2link.c`, `main/main.c`. S3 side: `src/v2transport.cpp`.

- **Startup:**
  1. The link starts with ASCII at 115200: host sends `RDY?` and `NFO?`, and the radio answers `ACK>`, info lines,
     and `CAP>xxxx` with its capability bits.
  2. Host sends `FRM1`, the radio sends `ACK>`, and both wait 20 ms (`V2_SWITCH_DELAY_MS`).
  3. Both switch to 2 Mbaud binary frames (`uart_switch_speed(V2_BAUD)` in `main.c` `processAscii()`). The first frame is `HELLO`.
- The C6 firmware is **v2-only** after startup. The old ASCII protocol (`legacytransport.cpp`) is not supported, so ignore it.
- **Frames:** `COBS(header{type,seq,flags} | payload | crc16) 0x00`, little-endian, packed.
  - Every non-response frame gets exactly one response (`ACK`, `NAK`, `HELLO_REPLY` or `STATUS`).
  - **ACK timeout: 30 ms**, with **3 retries** (same seq, flagged as a retransmit). The receiver drops duplicate seqs.
  - **Heartbeat: 1000 ms.**
- **Host → radio:** `HELLO`, `HEARTBEAT`, `SET_CONFIG` (802.15.4 channel, tx power, lock mode, LED),
  `SET_PENDING`, `CANCEL_PENDING`, `DATA_CHUNK` (≤240 B, window of 4), `DATA_DROP`, `GET_STATS`,
  `ALLOW_CLEAR`, `ALLOW_ADD`, `ALLOW_REMOVE`.
- **Radio → host:** `CHECKIN`, `DATA_NEEDED`, `BLOCK_SERVED`, `XFER_COMPLETE`, `XFER_TIMEOUT`, `TAG_RETURN_DATA`, `LOG`.
- **Block cache (`V2_CAP_BLOCK_CACHE`):**
  1. With `V2_PENDING_DATA_FOLLOWS`, the host pushes the whole image to the radio as `DATA_CHUNK`s up front.
  2. The radio then serves the tag's 4 KB block requests **locally**, without asking the host.
  
  This is why Wi-Fi latency should hardly matter: the tag never waits on a network round trip.
- **Allow-list and lock (`V2_CAP_ALLOW_LIST`):** the radio can be told to answer only listed tags.
  This could help with multiple hubs (see below).

### Over TCP instead of UART

- On the C6, all host I/O goes through `main/second_uart.c`:
  - `init_second_uart()`
  - `uartTx()`, `uartWrite()`, `uartRead()`
  - `uartFlushInput()`
  - `uart_switch_speed()`
  
  There is also one direct `uart_wait_tx_done(1, …)` call in `main.c` `processAscii()`.
- Plan: add `main/wifi_link.c` with the same functions backed by a **single-client TCP server**, chosen with a Kconfig
  option (`OEPL_HOST_LINK_UART` / `OEPL_HOST_LINK_WIFI`):
  - **Baud switch:** `uart_switch_speed()` does nothing, and the host simply continues with frames after `FRM1`/`ACK>`.
  - **`uart_wait_tx_done` call:** needs a guard or an equivalent.
  - **Wi-Fi:** STA mode with `WIFI_PS_MIN_MODEM` (modem sleep, leaves the radio to 802.15.4). mDNS name `oepl-hub-N.local`, TCP port **6639**.
  - **Debug output:** stays on the USB console.
  - **Client disconnect:** the radio should behave as after a host restart. Check what v2link does on a new `HELLO`.
- Concerns to verify:
  - **30 ms ACK timeout:** Wi-Fi jitter will cause retransmits. Dedup by seq makes them harmless, but the host's
    retransmit logic must be tolerant. If needed, raise the timeout for the TCP build only.
  - **Missed heartbeats:** what does the radio do when they stop? Check `v2link.c`.
  - **Coexistence:** Wi-Fi and 802.15.4 share the C6's single 2.4 GHz radio (time-sliced, ESP-IDF coex).
    The risk is missed tag frames. Test it.
    - Claim heard: "Wi-Fi and Zigbee can't run at the same time; the tag window is short, so it falls apart."
      Partly true: the radio can't receive both at once, so a tag frame that arrives during a Wi-Fi slot is lost.
      But tags retry and check in again on the next interval, so expect a lower hit rate, not total failure.
      Keep Wi-Fi quiet (no polling traffic), give 802.15.4 coex priority, and measure in step 5.
      Fallbacks: the USB hub variant or an ESP32 UART⇄TCP bridge (see Hardware).

## Multiple hubs

Stock OEPL already supports multiple APs, and **tags roam on their own**:
- The radio firmware offers channels `{11, 15, 20, 25, 26, 27}` (`main.c` `channelList`).
  The host sets a hub's channel with `SET_CONFIG`.
- The tag firmware scans all channels at boot and joins one AP. After several missed check-ins it rescans
  (`enableScanForAPAfterTimeout`, on by default). Tags can't be pinned to a hub without changing tag firmware, which we
  avoid.
- How the tag ranks APs when it hears more than one isn't verified yet (RSSI/LQI?). It's in the tag firmware's radio code,
  https://github.com/OpenEPaperLink/Tag_FW_EFR32xG22 (`oepl_radio.c`, `start_scan`).

Addon behaviour:
- One TCP connection per hub (hubs listed in the addon config). Give each hub a distinct channel at connect.
- Track `tag → hub` from `CHECKIN` events.
- Send `SET_PENDING` and the data only to the tag's current hub. If a tag hasn't been seen yet, send it to all hubs.
- **Roaming:** when a tag shows up on another hub, send `CANCEL_PENDING` on the old hub and re-send to the new one.
- **Hub reconnect:** re-send all pending data for that hub.
- Unlike stock multi-AP setups (`udp.cpp` syncs tag databases between APs), there's one database, so no sync is needed.

## Radio environment (the user's home, read 16 Nov 2026)

| What | Channel | Frequency |
|---|---|---|
| Wi-Fi UniFi U6 Lite | 6, 20 MHz | 2427–2447 MHz |
| Wi-Fi UniFi U7 Pro XG | 11, 20 MHz | 2452–2472 MHz |
| Zigbee (Zigbee2MQTT) | 802.15.4 ch 11 | 2405 MHz |
| Thread (`ha-thread-7d11`, SLZB-06P7) | 802.15.4 ch 15 | 2425 MHz |

OEPL channel plan:
- 11 and 15 are taken by Zigbee and Thread. 20 (2450 MHz) sits between Wi-Fi 6 and 11, so avoid it.
- **Hub 1: ch 26 (2480 MHz).** **Hub 2: ch 25 (2475 MHz)**, about 3 MHz above Wi-Fi 11, so watch it.
- Ideally the hubs associate with the U6 Lite (Wi-Fi ch 6), farther from 25 and 26.
- The SLZB-06P7 (Thread RCP) already uses TCP port 6638, so the hubs use **6639**.

## Hardware

- **Hubs:** 2× Heemol "ESP32-C6 Mini" (Super Mini style, ESP32-C6FH4 with 4 MB flash in the package, small ceramic
  antenna, USB-C on the native USB, BOOT and RST buttons, TX/RX labelled, probably GPIO16/17). Arriving about 19 Nov 2026.
  The ceramic antenna means short range, a room or two per hub.
  - Chip spec: 160 MHz RISC-V, 512 KB HP-SRAM, 16 KB LP-SRAM, 4 MB in-package flash. The Wi-Fi build uses
    205 KB of the 452 KB DIRAM statically, which leaves about 247 KB for heap (Wi-Fi needs some of that at runtime).
    The firmware's pins (USB 12/13, LEDs 22/23, default UART 2/3, CC1101 probe 0/1/4–7) aren't among the pins used
    by the in-package flash.
- **Fallback if coexistence is bad:** a plain ESP32 (several spares available) as a UART⇄TCP bridge (for example
  ESPHome `stream_server`), wired to a C6 running the stock firmware.
  - Wiring: TX/RX crossed, GND, plus optionally C6 EN for reset and GPIO9 for boot.
  - The addon doesn't change. It's the same byte stream, but the bridge must handle the 2 Mbaud switch.
- **Ready-made two-chip option:** an OEPL-style ESP32-S3 + ESP32-C6 AP board (Mini AP v3/v4 and similar). The S3 does
  Wi-Fi with its own radio, the C6 listens full time. It needs a bridge firmware for the S3 (not built yet).
  - **Chosen 10 Dec 2026 (user has a Mini-AP v3).** Plan, one step at a time:
    - [ ] Confirm the pins on the real board. Mini-AP **v3** uses upstream env `ESP32_S3_16_8_YELLOW_AP` (per the
      Mini-AP-v3 getting-started guide; matches schematic v1.4): S3 GPIO17 → C6 RX, S3 GPIO18 ← C6 TX (the radio
      link), S3 GPIO47 → C6 EN (`FLASHER_AP_RESET`), S3 GPIO21 → C6 GPIO9 (boot, `FLASHER_DEBUG_PROG`), S3 GPIO19/20
      ↔ C6 UART0 (`FLASHER_DEBUG_TXD/RXD`, flashing with `C6_OTA_FLASHING`), LED GPIO16, WS2812 RGB LED GPIO48,
      ST7789 172×320 TFT (MOSI 13, SCLK 12, CS 10, DC 11, RST 1, backlight via Q2 on GPIO14), CC1101 sub-GHz module
      on the C6. The C6 also has its own USB-C (GPIO12/13), so it can be flashed directly.
    - [x] C6: our firmware, UART variant, on the C6's link pins. Flash over its own USB-C.
      Done 10 Dec: fork `308c75f`, `sdkconfig.defaults` only (profile Default = TX GPIO3 / RX GPIO2, host link UART),
      `idf.py -B build-uart -D SDKCONFIG=sdkconfig.uart -D SDKCONFIG_DEFAULTS="sdkconfig.defaults" build`, merged to
      `hub-uart.bin`, erased and flashed over the C6's USB-C (`/dev/ttyACM0`). Stock backups of both chips (read twice,
      identical) are in `~/miniap-v3-backup/` with `RESTORE.txt` (not in git).
    - [x] S3 bridge firmware (ESP-IDF, in `firmware/`): Wi-Fi + Improv setup, mDNS like the C6 Wi-Fi build, one
      TCP client ⇄ UART byte pipe, follows the 2 Mbaud switch, C6 reset on request. Addon unchanged.
      Done 10 Dec: `firmware/s3-bridge/` (IDF v5.5.5, `idf.py build`; needs `install.sh esp32s3` once). Snoops `FRM1`
      → next `ACK>` from the C6 → 20 ms → 2 Mbaud; back to 115200 after 5 s without host bytes; a lone `RDY?` at
      2 Mbaud resets the C6. NVS at 0x9000 like the stock AP, so its stored Wi-Fi login is reused (flash without
      erasing; erase otadata 0xe000 once). Improv on UART0 (CH340 port). LED GPIO16 = host connected.
      **Tested on the user's board:** boots as `oepl-hub-fb98`, 192.168.50.205; `hubtool.py monitor` link up, 0
      retransmits/timeouts/bad frames; reconnect within 5 s and after the fallback both work.
    - [x] Add it to the addon as a third hub and check tag traffic through it. User reports it working (10 Dec).
    - [x] Status page on the TFT (`main/display.c`, esp_lcd ST7789, fonts from `gen_font.py`): hub name, Wi-Fi +
      RSSI, IP, addon connected, C6 link. Panel needs colour inversion on, RGB order, swap_xy + mirror X, row gap
      34. `draw_bitmap` is asynchronous: wait for `on_color_trans_done` before reusing the line buffer.
      Confirmed on the user's board 10 Dec.
    - [x] S3 updates over Wi-Fi (`main/ota.c`, port 80): `GET /` JSON status (model, fw, slot, ...),
      `POST /update/s3` with the .bin → other OTA slot → reboot. Rollback on: a new image that gets no Wi-Fi within
      60 s is rolled back. Tested 10 Dec: 8 s over Wi-Fi, addon reconnects by itself; junk rejected.
    - [x] Hub models in the addon (0.10.5): `hub_model()` reads the bridge's `GET /` (`model`), else C6 Wi-Fi / USB
      from the address. mDNS TXT `model`, `fw` on the bridge too.
    - [x] `POST /update/c6`: flash the C6 from the S3 (esp-serial-flasher, UART2: S3 **RX GPIO19, TX GPIO20** (the
      stock env's DEBUG_TXD/RXD names are from the C6's side), boot GPIO21, EN GPIO47; ROM loader, 460800, MD5
      verify). Body = merged image for offset 0 (`hub-uart.bin`). Drops the host while flashing, then resets the C6.
      Tested 10 Dec: 14 s over Wi-Fi, addon reconnects. A bad first block is rejected before the C6 is touched.
    - [x] Update buttons in the addon's Hubs tab (0.10.6): `POST /api/hub_update` → the bridge's `/update/s3|c6`.
      Tested from the addon code against the board (junk rejected, S3 update OK). Later: fetch published builds.
  RW612 and IW612 were looked at; IW612 rejected (companion chip, closed firmware). RW612 kept as a later option,
  see "RW612 notes" below.
  Off-the-shelf version: **Espressif ESP Thread Border Router / Zigbee Gateway board** (ESP32-S3 + ESP32-H2, UART,
  H2 reset/boot wired to the S3, PTA coex wires, optional Ethernet daughter board, about €15). Upstream has an H2
  radio build (`upstream/ARM_Tag_FW/OpenEPaperLink_esp32_H2_AP`).
  **On hold** until the C6 coexistence test (step 5) is done. Where to buy (Tinytronics, €15.50, in stock 16 Nov):
  https://www.tinytronics.nl/en/development-boards/microcontroller-boards/with-bluetooth/espressif-esp32-s3-esp32-h2-thread-zigbee-gateway-module
  Work needed if used: S3 bridge firmware, and our host-link changes ported to the H2 build (no Wi-Fi on the H2).
- **Simplest test setup:** one C6 on USB to the dev PC or the HA box, stock firmware, host link over USB serial.

## RW612 notes (researched 16 Nov 2026, on hold)

- NXP RW612: Cortex-M33 260 MHz, 1.2 MB SRAM, Wi-Fi 6 on 2.4 and 5 GHz, plus a second radio for Bluetooth LE or
  802.15.4. Ethernet (RMII) on chip.
- **Coexistence** (datasheet section 6, AN14121): a hardware arbiter decides who uses the radio, packet by packet.
  - One shared antenna: Wi-Fi 2.4 GHz and 802.15.4 are never active at the same time. Same problem as the C6.
  - With Wi-Fi on **5 GHz** (diplexer or a second antenna), 802.15.4 and Wi-Fi run fully at the same time.
    The FRDM-RW612 board has the diplexer, so this works with 5 GHz Wi-Fi.
  - Ethernet avoids the question completely.
- **Software risk:** the 802.15.4 radio runs a closed NXP firmware blob (`rw61x_sb_ble_15d4_combo`). The app talks
  to it as an OpenThread RCP (Spinel over an internal HDLC link). There is no direct register access. Raw frame
  TX/RX, channel and auto-ACK should be possible through Spinel, but it's unverified whether this is enough for the
  OEPL protocol. Zephyr supports it as "RCP host" (`samples/net/openthread/shell`, `prj-ot-host.conf`).
  The OEPL radio code would need a port from ESP-IDF to Zephyr or the MCUXpresso SDK.
- **Hardware:** FRDM-RW612 dev board (large, has Ethernet and a debugger). Modules: u-blox IRIS-W101/W106
  (14.6 × 16.8 / 20.9 mm), Murata Type 2FR (12 × 11 mm), CEL CMP4612. No small hobby board found yet.
- **First step if resumed:** on a FRDM-RW612, check whether Spinel can send and receive raw OEPL frames on one
  channel (with auto-ACK) before porting anything.

## Tags

- **Main test tags:** SoluM EL058F5W4C (M3 5.85" BWRY, 792x272, two cascaded JD controllers), on OEPL tag firmware.
  - Support for them is upstream-pending:
    - Tag firmware: https://github.com/OpenEPaperLink/Tag_FW_EFR32xG22/pull/49
    - Tag type `94.json` (hwid 0x94, `usetemplate` 65): https://github.com/OpenEPaperLink/OpenEPaperLink/pull/638
  - Image data: 2 bpp, 4 colours (0 black, 1 white, 2 yellow, 3 red). The panel needs no special pixel reordering
    from the host on OEPL. The tag firmware handles that.
- **Tag 1, OEPL MAC `8C73DAFFFE5D531B`** (label on the tag: `EF70A4D777DF`): debug-unlocked, on OEPL. Use it for tests.
- More OEPL tags work as long as their tagtype JSON exists.

## Toolchain

- **C6 firmware:** ESP-IDF **v5.5.5**, as in OEPL CI (`.github/workflows/release.yml`, `espressif/esp-idf-ci-action@v1`).
  Not installed yet. Choose one:
  - (a) local install inside this repo's `toolchain/` (git-ignored), or
  - (b) build with GitHub Actions using the same CI action.
- **Flashing:** `esptool.py` is installed on the dev PC.
- **Host side:** Python, standard library only where possible. Note that the addon ships as a Docker image, so it can
  have dependencies, but keep them minimal.
- **OEPL source:** clone upstream rather than copying it in. Work on a fork branch of
  https://github.com/OpenEPaperLink/OpenEPaperLink (the user's fork: https://github.com/ScuttleSE/OpenEPaperLink).

## Plan

1. [ ] **Toolchain:** choose (a) or (b), then build the stock C6 radio firmware unchanged and flash a C6.
   (Only the flashing is left.)
   - Chose (a). ESP-IDF v5.5.5 is in `toolchain/` (`IDF_TOOLS_PATH=toolchain/.espressif`, Python 3.14).
     The fork is cloned at `upstream/` (git-ignored). The stock C6 build works. Flashing waits for the boards (~19 Nov).
     Boards arrived 17 Nov. First board on `/dev/ttyACM0`: ESP32-C6FH4 rev v0.2, 4 MB, MAC `98:88:e0:70:e7:f4`.
     Some USB-C cables carry only power, so the board does not enumerate.
     Flashed the `build-usb` firmware (fork `44433a0`). `hubtool.py monitor /dev/ttyACM0 --channel 25` works: link up
     (fw 0024, caps 004B, 256 KB cache, 250 slots), heartbeats OK. One link timeout early on. No tags heard yet.
     On channel 11 (stock AP `192.168.50.205` is on auto → 11) it hears real tags while the stock AP still runs:
     `0000021ECCFF3B14` (−79…−85 dBm) and `0000021A7E103B18` (−91 dBm). `CHECKIN` events arrive, radio tx follows rx.
     Open: the link counted 2 "bad frames" from the radio in ~70 s. Find out why before step 3.
     **Fixed** (fork `5227813`): they were `E (…) RADIO: TX Err: 2` lines from `ESP_EARLY_LOGE` in `radio.c`. ROM printf
     also writes to USB Serial/JTAG (ROM channel 2, turned on by IDF startup), whatever the console setting is.
     `host_usb.c` and `improv.c` now call `esp_rom_install_channel_putc(2, NULL)`. After the fix: 0 bad frames in 10
     check-ins. Tags seen so far: `0000021ECCFF3B14`, `0000021A7E103B18`, `8C73DAFFFE5D531B`, `0000017C3F4F4119`.
     The single link timeout at startup was the `HELLO` probe that `connect()` sends first, which a radio in ASCII
     mode doesn't answer. It no longer counts as a timeout.
   - Fork branch **`host-link`** (`ScuttleSE/OpenEPaperLink`): Kconfig choice `OEPL_HOST_LINK_UART` (default, as
     stock) / `OEPL_HOST_LINK_USB` (native USB Serial/JTAG, new `main/host_usb.c`). Uses `uartWaitTxDone()` instead of
     the direct `uart_wait_tx_done` call. In the USB build the debug console is on UART0 only. Build in
     `ARM_Tag_FW/OpenEPaperLink_esp32_C6_AP`:
     `idf.py -B build-usb -D SDKCONFIG=sdkconfig.usb -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.host-usb" build`.
     Both builds compile. The Wi-Fi option (`OEPL_HOST_LINK_WIFI`) goes into the same choice later.
   - Watch out: on the USB build the host must not reset the chip through DTR/RTS when it opens the port.
2. [ ] **`hubtool.py` over USB serial** (stock firmware, no Wi-Fi yet):
   - ASCII startup, `FRM1`, 2 Mbaud, v2 frames (COBS, CRC16, seq, ACK and retries, heartbeat)
   - `SET_CONFIG` the channel
   - log `CHECKIN`s from tag 1
   
   Design it for several hubs from the start (one link object per hub).
   - **Written and tested against a simulated hub** (16 Nov). Not yet tested against a real C6.
     - `oeplhub/` (stdlib only, reused by the addon later): `v2proto.py` (framing, structs), `transport.py`
       (serial: native USB or `uart:` adapter, and TCP), `link.py` (`HubLink`: startup, requests with retries,
       chunk window, events with ACK and dedup, heartbeat, 3 missed means link lost), `fakehub.py` (simulated radio
       with fake tags, `--loss` and `--jitter`).
     - `tools/hubtool.py monitor HUB... --channel 26 25`, `push HUB --mac --file`, `fakehub`.
     - On connect it tries `HELLO` first, so it can pick up a radio that is still in v2 (host restart within 5 s).
       Otherwise it does the ASCII startup.
     - Works against the simulated hub with 5% frame loss each way and 15 ms jitter, in both cache-preload and
       `DATA_NEEDED` modes.
3. [x] **Push one image** to tag 1: `SET_PENDING` with `DATA_FOLLOWS`, then `DATA_CHUNK`s, and wait for `XFER_COMPLETE`.
   - **First real push, 17 Nov:** tag `8C73DAFFFE5D531B` (0x94, fw 0x2B), channel 11, stock AP off. 792×272 BWRY
     test image → type 0x30, 4331 bytes. Preloaded to the cache in 26 ms. Offered on the next check-in;
     `XFER_COMPLETE` 1.5 s after the check-in. Block 0 needed re-requests (42 → 20 → 4 → 1 parts) at −64 dBm. Compare
     with the stock AP. **The image shows on the tag.** The BWRY panel takes a while to refresh after `XFER_COMPLETE`,
     so wait before deciding a push failed.
   - **Re-request pattern** (17 Nov, 3 fresh images, −57…−59 dBm): block 0 is always 42 → 18 → 2 parts. Block 1 is
     1–2 parts. The pattern repeats too exactly to be random RF loss. Probably the tag misses parts while it is
     busy during the back-to-back burst. The burst code is unchanged from upstream, so the stock AP does the same.
     It costs about 1 s per image. Not changed. If needed later: try a small gap between burst frames.
   - Pushing the same image again: the tag already has that dataVer and answers `XFER_COMPLETE` without a download.
   Use `94.json` for the format. Check against `newproto.cpp` and `v2transport.cpp` (the dataType, the image header, and
   whether G5 or raw is used).
   - **Encoder written** (`oeplhub/imageenc.py`, a port of `colorquant.h` and `makeimage.cpp`; needs Pillow).
     `hubtool.py push HUB --mac … --image x.png --tagtype 94.json --tag-fw 0x…` works against the simulated hub.
   - Format for 0x94 (from the stock AP):
     - **Palette:** index = order in `colortable`: 0 white, 1 black, 2 red, 3 yellow. Pixels are quantised from
       RGB565.
     - **Bit planes:** plane 0 = index 1 or 3, plane 1 = index 2 or 3 (so yellow is set in both). Row-major, MSB
       first, no row padding, `ceil(w*h/8)` bytes each.
     - **dataType:** `0x30` ZLIB if tag fw ≥ `zlib_compression` (0x27). Otherwise `0x21` RAW_2BPP (plane 0 then
       plane 1), or `0x20` if nothing is red or yellow. 94.json has no `g5_compression`, so no G5 (not implemented).
     - **ZLIB file:** `u32 uncompressed size` + a zlib stream with a **4 KB window** (`wbits=12`, header `48 C7`, the
       same bytes as the AP) of `[6, w u16, h u16, bpp]` + plane 0 + plane 1.
     - **dataVer:** first 8 bytes of the file's MD5, little-endian.
     - **dataTypeArgument:** `lut:2 | preload:1 | specialType:5`, LSB first.
     - The integration's default dither is ordered (2). The AP decodes JPEG with TJpgDec, so pixels may differ
       slightly from Pillow. Byte-identical files aren't expected.
   - Open: read tag 1's firmware version from a real check-in (that decides zlib).
   - **Checked against the running stock AP** (16 Nov): tag 1 reports fw `43` (0x2B), `imgtype 48` (0x30 ZLIB).
     Its current file (`docs/ap-samples/tag1-8C73DAFFFE5D531B.raw`) has the same structure as our encoder's output:
     size 53862, zlib header `48 C7`, inner header `06 1803 1001 02`, and `hash` = MD5[:8]. There was no pixel
     comparison, because the source JPEG is gone from the AP.
4. [ ] **C6 firmware Wi-Fi transport** (`wifi_link.c`, Kconfig switch, mDNS, power-save off). Point `hubtool.py` at
   `oepl-hub-1.local:6639` and repeat steps 2–3.
   - **Written and compiles** (16 Nov, branch `host-link`): `main/host_wifi.c`, Kconfig `OEPL_HOST_LINK_WIFI`.
     Not tested on hardware.
     - Build: `idf.py -B build-wifi -D SDKCONFIG=sdkconfig.wifi -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.host-wifi" build`.
       Set SSID and password with `menuconfig` (`OEPL config`) or in a local defaults file. Never commit them.
       If they're empty, the hub uses the credentials stored in NVS (for Improv later).
     - STA mode, `WIFI_PS_MIN_MODEM` (changed from `WIFI_PS_NONE` on 16 Nov so 802.15.4 gets the radio between
       beacons; host→hub latency up to one DTIM interval, check in step 5), auto-reconnect.
     - 802.15.4 coex priority raised in `radio.c` (`esp_ieee802154_set_coex_config`): idle LOW, txrx HIGH, txrx_at
       HIGH (IDF default IDLE/LOW/MIDDLE). Idle listening isn't HIGH, or Wi-Fi would never get the radio. mDNS hostname `oepl-hub-xxxx` (last 2 MAC bytes; can be set in
       Kconfig) plus service `_oepl-hub._tcp`. TCP server on port 6639, one client, a new client replaces the old one.
       TCP_NODELAY, keepalive 5+2×3 s.
     - On client disconnect the radio keeps its v2 state and falls back to ASCII after 5 s, as on UART.
       `HubLink.connect()` handles both cases (it tries `HELLO` first).
     - Own partition table `partitions-wifi.csv`: nvs, otadata, 2 × 1.8 MB app slots (ready for OTA), no littlefs (the
       radio doesn't use it). Built with `-Os`: 0xDB290 bytes, 47% of a slot. With the stock 1 MB partition and
       `-Og` it was 95%.
     - Since the build uses `-Os` instead of stock `-Og`, check the radio timing (`lateMs` in `BLOCK_SERVED`).
   - **First hardware test, 17 Nov.** The installer's Improv setup failed: the network list was empty, and connecting
     timed out and dropped back to the dialog. Cause: `esp_coex_wifi_i154_enable()` was never called (log showed
     `coexist: 0`). Once the 802.15.4 receiver started, Wi-Fi got no radio time: scans before `radio_init` found 8 APs,
     scans after it found none, and auth timed out (reason 2/201). Fixed in fork `32073bc` (`radio.c`, Wi-Fi build
     only). Also: Improv scan failed silently while the driver kept reconnecting (`ESP_ERR_WIFI_STATE`). Reconnecting
     now pauses during a scan. New RPC `0xFE` returns the last disconnect reason and scan count.
     After the fix, board 1 joined on Wi-Fi ch 6, −67 dBm, `192.168.50.133` (`oepl-hub-e7f4`). Improv state, info and
     scan all work.
     - Debug trick without a UART adapter: a throwaway build with the console on USB and Improv off
       (`-D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.host-wifi;<file with CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y,
       CONFIG_OEPL_IMPROV_SERIAL=n>"`, its own `-B` dir).
     - The "unreachable" problem was not a firewall. The hub dropped off Wi-Fi.
   - **Coexistence findings, 17 Nov** (board 1, AP on Wi-Fi ch 6, −67…−72 dBm; tags on 802.15.4 ch 11 = 2405 MHz):
     - `WIFI_PS_MIN_MODEM`: the hub stops answering (no ARP, "no route to host") while it still reports itself
       connected. With `WIFI_PS_NONE`, pings answer for minutes (on 802.15.4 ch 25, idle).
     - Our raised coex priorities (idle LOW, txrx/txrx_at HIGH): fine on 802.15.4 ch 25. About 6 s after the
       switch to ch 11: `bcn_timeout`, disconnect (200), then only 201 "no AP found". Never recovers.
     - IDF default priorities (no `esp_ieee802154_set_coex_config`): Wi-Fi stays up on ch 11. Ping is 0% loss but
       avg 213 ms, max 790 ms. The host link needs `--ack-timeout 1000` (the default 30 ms gives retransmits and
       reconnects); then 0 retransmits and check-ins arrive. **But bursts barely reach the tag:** it re-requests
       31–35 of 35 parts every round, and the image never completes.
     - So the radio time-slicing is the problem, not the link protocol. Next ideas: HIGH only for TX (`txrx_at`)
       or only during a burst, MIDDLE for txrx; Wi-Fi on a channel far from the 802.15.4 channel; then the
       two-chip fallback (S3+C6 board) if none works.
     - Host side: Wi-Fi hubs need a larger ACK timeout (about 1 s). The radio's own event-ACK wait (30 ms, 3 tries)
       is also too short over Wi-Fi, so make it larger in the Wi-Fi build.
     - **Burst boost works** (fork `82dfc1f`, local only, not pushed yet): IDF default priorities normally, and
       idle LOW / txrx HIGH / txrx_at HIGH from burst start until 100 ms after it (`radioCoexBoost()`). Each boost
       lasted 120–330 ms. Image over Wi-Fi: 36 → 15 → 2 parts, `XFER_COMPLETE`. Wi-Fi stayed up, with no beacon
       timeout. Also `WIFI_PS_NONE`.
     - Host (`dcbb3ae`, local only): the startup waits (`HELLO` probe, `RDY?`/`NFO?`/`FRM1`) scale with
       `--ack-timeout`. Fixed a TCP read/close race (`'NoneType' has no attribute 'recv'`).
     - Radio-side event-ACK wait is 1 s in the Wi-Fi build (`v2link.c`, local). After that, no more `no answer from
       the S3`. Push: 36 → 14 → 2 parts, complete.
     - The host's ACK timeout now defaults per transport: 30 ms for USB/UART, 1000 ms for TCP (`Transport.ack_timeout_ms`,
       local). `--ack-timeout` only overrides it. A Wi-Fi push without the flag completed.
     - **50-push coexistence test passed** (17 Nov, 20:41–21:42): 50/50 `XFER_COMPLETE`, each on the first offer, 0 link
       errors or reconnects. Times 39–76 s (median 72 s, about one tag check-in interval). Every image: block 0 had
       34–38 → 13–16 → 1–3 parts, the same pattern as over USB. The firmware log was lost after the first reset, so
       no firmware-side counts.
     - Pushed 18 Nov: fork `308c75f`, installer version `2026.11.18-308c75f`. Next: reflash board 1 with the
       installer (tests Improv), then run the 50-push test again on a plain USB charger (no PC).
     - **Charger test, 18 Nov 07:41–08:46** (installer firmware, Improv setup worked, board on a USB charger):
       49/50 OK. Median 73 s. 2 pushes needed a second offer. Same burst pattern.
       The failure was push #1: the host link dropped ("3 heartbeats missed") 30 s after link-up, right after the
       first two bursts. `hubtool push` doesn't reconnect, so it waited out its 180 s. No firmware log (no USB).
       Every later push connected fine. Open: find out why (Wi-Fi hiccup or a firmware stall), and make the host
       reconnect and resume a pending push (the addon's `Core` should do this; check it).
     - Host recovery (18 Nov): `Core` already reconnects (`_keep_up`, every 3 s) and re-announces queued items in
       `_on_state`. An `XFER_COMPLETE` lost during a drop heals itself: the tag answers `XFER_COMPLETE` at once
       when it is offered the same dataVer. `hubtool push` now does the same: on a lost link it reconnects and
       offers the data again until `--timeout`. Tested by killing and restarting the fakehub mid-push, and with a
       normal push to the real hub.
   - **Board 2** (`98:88:e0:72:ec:9c`, `oepl-hub-ec9c`, 18 Nov): arrived with empty flash, so it loops with
     `invalid header: 0xffffffff` and a WDT reset about every 3 s (normal for a blank board). After the installer
     flash it stayed in ROM download mode (`boot:0x0 USB_BOOT`, "wait usb download"), so Improv got no answer.
     Unplugging and replugging it fixed that. If Improv is silent after flashing, power-cycle the board.
   - **Roaming test, 18 Nov** (both hubs on USB chargers, Wi-Fi only): hub 1 `.133` on ch 11, hub 2 `.109` on ch 25.
     Tag `8C73DAFFFE5D531B` (0x94) was on hub 1. Hub 1 unplugged at about 09:13. The tag first checked in on hub 2
     (ch 25) at 09:29, **about 16 min later**. Before that, hub 2 heard 3 unrelated frames and sent nothing. Then an
     image push through hub 2 completed. The tag waits a long time before it scans, which is why it took 16 min.
     Look into how the tag decides to rescan, and whether the host can do anything about it (it can't change tag
     firmware).
     - Gotcha: a hub takes **one TCP client**, and a new one replaces the old one. Two host programs on one hub keep
       knocking each other off ("connection closed by the hub" over and over). The addon must be the only client.
5. [x] **Coexistence test:** 50+ image pushes over Wi-Fi. Count `XFER_TIMEOUT`s, retransmits and missed check-ins.
   If it's bad, use the ESP32-bridge fallback.
6. [x] **Roaming test:** two hubs on channels 25 and 26. Power one off and confirm that the tag rescans, appears on the
   other hub, and gets its pending image.
7. [ ] **Addon:**
   - **Base written and tested against simulated hubs** (16 Nov), not yet against HA:
     - `PYTHONPATH=addon python -m oeplhub.server --data DIR --hub HOST[:PORT]@CH ... --tagtypes tagtypes --port 8080`. Needs
       `requirements.txt` (aiohttp, Pillow).
     - `oeplhub/core.py`: the AP logic, after `newproto.cpp`. Per-tag queue (a new plain image replaces queued
       images), announce the head to the tag's hub (or to all hubs if unknown or its hub is down), preload into the
       radio cache, `DATA_NEEDED`, `XFER_COMPLETE` (hash = MD5[:8], `/current/<MAC>.raw`), `XFER_TIMEOUT`, commands
       (`0xAF`: reboot, scan, reset, deepsleep, LED), lock modes, and roaming (`CANCEL_PENDING` on the old hub,
       announce on the new one).
     - `oeplhub/server.py`: `/`, `/ws`, `/get_db` (paged, `continu`), `/sysinfo`, `/get_ap_config`, `/save_apcfg`,
       `/save_cfg`, `/tag_cmd`, `/led_flash`, `/imgupload`, `/reboot`, `/current/*`, `/tagtypes/*`, plus `/api/hubs`
       (ours). `sys` is sent every 5 s.
     - `oeplhub/tagdb.py` (tag records, the same fields as `fillNode()`, `data/tagDB.json`),
       `oeplhub/tagtypes.py` (local `tagtypes/` first, then upstream GitHub, cached).
     - `tagtypes/94.json` is kept here until upstream PR #638 is merged.
     - `tests/e2e_fake.sh`: two simulated hubs, a command plus an upload, then roaming and a second upload.
       Everything passes.
     - **Tested with the real HA integration** (16 Nov), with the addon on the dev PC and a simulated hub holding two
       fake tags. HA's config flow, `get_db`, the websocket and `drawcustom` → `/imgupload` → encode → preload →
       `xfer complete` all worked, and the decoded image matched. The stock AP's entry had to be disabled (one AP
       only, see below).
     - **Type 0x94 can't be drawn from HA yet:** the integration only gets tag types from upstream GitHub `master`
       (`tag_types.py`), and `94.json` waits for PR #638. Until then HA reports "Unexpected error getting tag type
       … 148". The test used `--hw 0x41`.
     - **Pending items survive a restart** (16 Nov): `data/pending.json` plus `data/pending/<ver>.bin`, saved on
       every queue change, restored at start, re-announced when each hub comes up. Tested with a restart between
       upload and check-in.
     - **Addon 0.3.0** (16 Nov), tested against simulated hubs, not yet on HA:
       - Per-tag settings (alias, rotate, LUT, invert) in a panel dialog via `/save_cfg`. Invert swaps palette
         entries 0 and 1 in `imageenc.encode()`, like `spr2color()`.
       - Quiet hours and time zone: the `timezone` setting sets `TZ` for the addon. `_idle_requests()` ports
         `prepareIdleReq` from `contentRunner`: 10 s before to 30 s after a tag's expected check-in, with nothing
         queued, it sends `SET_PENDING` type `NOUPDATE` with `min(nextupdate, maxsleep)` minutes, or until
         `sleeptime2` minus 2 during quiet hours. Like the stock AP, this is skipped while websocket clients are
         connected and `stopsleep` is 1, and the HA integration is a websocket client. So with defaults, tags
         don't get long sleeps while HA is connected.
       - Per-tag check-in interval (0.10.7, 29 Dec): `maxsleep` in the tag record (minutes, 0 = global setting),
         set in the tag dialog via `/save_cfg`. It overrides the global `maxsleep` and `stopsleep`; quiet hours
         and an earlier `nextupdate` still win. Checked with a stubbed core and the simulated hubs, not yet on a real tag.
       - `/jsonupload` (content mode 19): `oeplhub/jsondraw.py` renders the elements with Pillow (text, textbox,
         box, rbox, line, triangle, circle, image, rotate). VLW fonts and Signika-SB.ttf are downloaded from
         upstream `ESP32_AP-Flasher/data/fonts` into `data/fonts` on first use (not vendored, for licensing).
         VLW placement follows TFT_eSPI. TTF text uses Pillow, so it differs a little from TinyTTF. `image`
         elements load files from the addon data dir. The preview is wrong for JSON that uses `rotate` 1/3,
         because it decodes with the tag type's own `rotatebuffer`.
       - Tag firmware: `GET/POST /api/tag_fw`. It looks up `binaries/Tag/tagotaversions.json` in `repo` (the
         chroma variation is taken from the MAC, as in `main.js`), downloads the `.bin`, checks its MD5 and
         queues `DATATYPE_FW_UPDATE`. A manual `.bin` upload is also possible. Content mode is set to 5, as the
         stock UI does.
       - `addon/CHANGELOG.md` (HA shows it on update). Bump `version` in `config.yaml` and add an entry for
         every release.
     - **Addon 0.4.0** (16 Nov), tested against simulated hubs:
       - `/backup_db` (our `tagDB.json`, same format as the stock one) and `/restore_db`. Restore **merges**: tags
         in the file are added, or get alias/rotate/lut/invert back, and other tags stay. The stock AP's restore
         replaces the whole DB.
       - `POST /api/import_ap host=…`: reads a stock AP's `/backup_db`, merges it, and copies `/current/<MAC>.raw`
         for tags that have no image here yet. Tested with a second addon instance standing in for the AP.
       - `/set_var`, `/set_vars`, `GET /api/vars`. Variables are kept in `data/variables.json`; the stock AP keeps
         them in RAM only. On a change, content-mode-19 tags whose JSON contains `{key}` are redrawn, like
         `checkVars()`.
       - Panel: an Upload image button on each card (the browser scales and crops to the tag size and rotation,
         then sends a JPEG to `/imgupload` with dither 1), alerts above the tag list (low battery, overdue,
         wakeupReason 0xE0), and a Backup tab (download, restore, import, variables).
     - **Addon 0.5.0:** an image picker for HA's media folder. `config.yaml` maps `media:ro`, and `run.sh` passes
       `--media /media`. `GET /api/media?path=` lists folders and images, `GET /api/media/thumb?path=` returns a
       240 px JPEG, and `POST /api/media/upload mac path dither` fits the image to the tag size (respecting
       rotation) with `ImageOps.fit` and then calls `upload_image`. Paths are confined to the media dir. Only
       the local media folder is covered; other HA media sources (cameras, …) would need `homeassistant_api` and
       the media_source websocket.
     - **Addon 0.5.1:** `addon/translations/en.yaml` gives the options names and help text (nested `fields` for the
       hub list). The channel is optional (`int(11,27)?`). Hubs without one get the first free channel from
       `AUTO_CHANNELS` = 26, 25, 20, 15, 11, skipping channels set on other hubs.
     - Groups: not needed in the addon. The HA integration's actions accept `label_id` and `area_id` targets (see
       `services.py`), so HA labels serve as tag groups.
     - **Addon 0.10.0** (18 Nov): content mode 10 "QR code" (`oeplhub/qrcontent.py`, needs `segno`, installed with
       pip in the Dockerfile). Types: URL, Wi-Fi, vCard, tel, SMS, mailto, geo, VEVENT, text; fields per type in the
       tag dialog. Drawn once when the settings are saved (`draw_qr`). Wide panels: code left, caption right.
       Tested by rendering 0x94, 0x12 and 0x01 locally; not yet on a real tag or in the addon container.
     - Not yet / skipped: other content modes (clock, weather, …), tag mirroring, the stock drawing tool.
     - **Panel title:** HA only re-reads `panel_title` when it registers the panel. After a change, toggle "Show in
       sidebar" or restart HA.
     - **Addon 0.6.0** (18 Nov): the host-side fixes from the hardware tests (per-transport ACK timeout,
       startup waits, TCP race, the HELLO probe isn't counted). Next: the user updates it in HA, sets hubs
       `192.168.50.133`@11 and `192.168.50.109`@25, and points the integration at the addon (stock AP off).
       Test drawcustom on a 0x01/0x12 tag and panel upload on 0x94 (PR #638 still open on 18 Nov).
     - **Addon 0.7.0** (18 Nov): a test image per tag (`oeplhub/testimage.py`: border, TL/TR/BL/BR, LEFT/RIGHT, one
       bar per `colortable` entry with its name, 1 px line patterns; canvas swapped for rotate 1/3; sent with
       dither 0 as PNG; 0.7.1 adds a line with the alias, or the MAC if there is none). Panel button and `POST /api/test_image mac=`. Skips an image whose dataVer is already
       queued for the tag. `/sysinfo` `buildversion` = `BUILD_VERSION`.
     - **Addon 0.8.0** (18 Nov): content mode 27 "Electricity prices" from a Nordpool (HACS) sensor instead of
       ENTSO-E. `modecfgjson` `{"entity", "interval"}`. `oeplhub/haapi.py` (Supervisor `/core/api/states`, or
       `HA_URL`/`HA_TOKEN` for local runs), `oeplhub/pricechart.py` (`raw_today`/`raw_tomorrow`, `price_in_cents`; next
       24 h from now, current price large, bars ≥ avg+35% of (max−avg) in the accent colour, midnight dotted, the
       cheapest 60 min window in the footer; öre/øre/cent). `Core._run_content()` in housekeeping, redraws every
       interval (≥ 5 min), `nextupdate` = next redraw, and the dataVer dedup skips unchanged charts. Panel: a
       Content select in the tag dialog. Fonts: DejaVu Sans (`font-dejavu` in the image). Tested locally with a fake
       HA API and a fakehub 0x12 tag. Not yet with the user's real sensor (`raw_today` format assumed).
       0.8.1: on the real HA the user saved mode 27 with an empty entity (the placeholder looked filled in).
       Now a sensor dropdown (`GET /api/price_sensors`: entities with a `raw_today` list), an empty entity
       auto-picks the only Nordpool sensor, and the version is read from `config.yaml` copied into the image (HA
       did not pass `BUILD_VERSION`).
       0.8.2: `SUPERVISOR_TOKEN` wasn't in run.sh's environment (the base image's s6 `/init` runs CMD without the
       container env). `haapi` falls back to `/run/s6/container_environment/SUPERVISOR_TOKEN`.
       0.9.0: `pricechart.render()` is now a port of the stock `content_dayahead.inl`: template "27" via
       `usetemplate` (0x12 → 0x02, 0x94 → 0x41), `calculateDataRange` (from 1 h ago, about 5 px bars, earlier bars
       fill the area), percentile colours (black/darkgray/pink/red at 40/80/90; bpp 3/4 and highlight_color 3
       variants), `calculateYAxisScale`, label spacing, the arrow and dashes, cheapest 3 h block per day (lightgray),
       VLW fonts via `jsondraw.Fonts`, ordered dither 2 like the stock AP. Price = öre/cent per kWh (stock: cents).
       0.10.8 (29 Dec): `_fit_layout()` resizes the template's bar area when it doesn't match the display (0x94 inherits
       360x110 px from a 384x168 type via 0x41; also other wide types and portrait rotation). Matching types keep the
       stock layout. `fonts/calibribNN` heads now use Signika as in the stock AP. Rendered locally for all upstream
       types with made-up prices; not yet seen on the real tag.
   - tag DB, kept in `/data`
   - encoding from the official tagtype JSONs
   - HTTP and websocket API compatible with the stock AP, so the official OEPL HA integration works against it
   - **Own web UI, styled like Home Assistant (not a copy of the stock `wwwroot/`):**
     - an ingress panel, so the hub shows up as an item in HA's left sidebar
     - the stock UI's sections (tags, AP/hub settings, logs, …) become HA-style tabs at the top of the panel
     - follows the HA theme (light/dark, colours) where the ingress iframe allows it
     - shows the hubs too: link state, channel, stats
     - **First version written** (16 Nov, addon 0.2.0), checked locally in headless Chromium (light and dark), not
       yet seen inside HA. `addon/www/index.html`, plain HTML/JS, no build step, relative URLs (ingress). Tabs: Tags
       (cards with preview, hub, last seen, next check-in, battery, signal, transfer progress; rename, refresh, LED,
       clear, reboot, scan, delete), Hubs (`/api/hubs`, every 5 s), Settings (part of `save_apcfg`), Log
       (websocket). Theme: copies HA's CSS variables from the parent page (same origin in ingress), else
       `prefers-color-scheme`. Previews: `/api/preview/<MAC>` renders `current/<MAC>.raw` to PNG with
       `imageenc.decode()` (round trip tested for all buffer rotations). Tag records now carry `hub` in
       `to_json()` too (extra key for the stock API).
     - The hub installer stays in `web/` (GitHub Pages); it was briefly moved into `addon/` by mistake.
   - **HA addon packaging done** (16 Nov). The repo is an addon repository (`repository.yaml`; HACS can't install
     addons). The addon lives in `addon/` (code moved there, since HA builds from the addon folder): `config.yaml`
     (slug `oepl_multihub`, options `hubs: [{spec, channel}]` and `verbose`, ingress on 8080, port 80 on the host for
     the integration, `uart`/`usb` for USB hubs), `build.yaml` (HA Alpine base 3.20), `Dockerfile` (aiohttp and
     Pillow from Alpine packages), `run.sh` (`--config /data/options.json`, data in `/data`). Run locally with
     `PYTHONPATH=addon python -m oeplhub.server …`.
   - **Works end to end from the installed addon** (16 Nov): builds and installs on the user's HA, ingress panel shows
     the placeholder page. With a simulated hub on the dev PC (`192.168.0.3:16650`, two fake 0x41 tags) in the
     options and the integration added with the HA host as AP address: `drawcustom` → pending → transfer complete.
8. [ ] **Easy install for other users** (after step 4):
   - Publish two hub variants: **Wi-Fi** (the normal case) and **USB** (a hub plugged into the HA machine; no Wi-Fi,
     so no coexistence issues). The UART variant is the stock build for S3-based APs and stays only as the upstream
     default.
   - GitHub Actions builds the hub firmware and attaches a merged `.bin` (flashed at 0x0) to each release.
   - A GitHub Pages site with **ESP Web Tools**: an "Install" button that flashes over USB from Chrome or Edge.
   - **Improv Serial** in the hub firmware, so the install page can set the Wi-Fi details right after flashing,
     with no Wi-Fi details compiled in.
   - **Done and live** (16 Nov), not yet tested with a board: **https://scuttlese.github.io/oepl-multihub/**
     - `.github/workflows/firmware.yml` builds the fork at the commit in `firmware/upstream-ref` with
       `firmware/build.sh` (`espressif/esp-idf-ci-action`, IDF v5.5.5), merges `hub-wifi.bin` and `hub-usb.bin`
       (flash size fixed to 4 MB), writes the ESP Web Tools manifests, and deploys `web/` to Pages. It runs on
       pushes to `firmware/`, `web/` or the workflow, or by hand. **After changing the fork, update
       `firmware/upstream-ref`.**
     - The manifests set `new_install_prompt_erase`. Erasing is recommended, because the Wi-Fi build has its own
       partition table.
     - Improv Serial (`main/improv.c` in the fork, `OEPL_IMPROV_SERIAL`, on by default in the Wi-Fi build) on the
       native USB port: state, device info, Wi-Fi scan, and Wi-Fi settings (stored in NVS by the driver, 20 s to
       get an IP). In the Wi-Fi build the debug log is on UART0 only (TX/RX pins).
9. [ ] **Later:** tag OTA (same block mechanism), C6 radio OTA over Wi-Fi, content modes, an upstream PR for the Wi-Fi
   transport.

### Findings from the source (16 Nov 2026)

- **Host link pins:** in stock firmware the host link is UART1 on GPIO, not the native USB. The default profile uses
  TX GPIO3 and RX GPIO2 (`second_uart.h`). The native USB is only the debug console. So "C6 on USB with stock firmware"
  needs a USB-UART adapter that can do 2 Mbaud, wired to GPIO2 and GPIO3.
- **Host loss:** with no frames from the host for 5000 ms (`V2_LINK_LOST_MS` in `main.c`), the radio calls `v2Stop()`
  and goes back to ASCII at 115200. Queued events are dropped, because the host re-sends everything after it negotiates
  again. Pending data and the block cache stay. A new host must do `RDY?`/`NFO?`/`FRM1` again.
- **Second `HELLO`** (while still in v2): it is answered with `HELLO_REPLY` and is never treated as a duplicate.
  It does not reset the radio's seq or its event queue. A clean reconnect is: go silent for more than 5 s, then do ASCII
  startup again.
- **Events:** the radio sends one event at a time (stop-and-wait) and waits 30 ms for the ACK, with 3 retries. After
  that it marks the link down and sends again when the next host frame arrives. Nothing is lost, so a slow ACK over Wi-Fi
  only costs time. The host must ACK every event except `LOG`, and must drop a repeated seq after ACKing it.
- **The S3** treats 3 missed heartbeats as a lost link.

## Home Assistant integration: the API it uses

Checked 16 Nov 2026 against https://github.com/OpenEPaperLink/Home_Assistant_Integration (master), Wi-Fi AP mode only.
The BLE parts don't touch the AP. The addon must serve these on port 80, with the same paths and formats as the
stock AP:

| Endpoint | Used for |
|---|---|
| `GET /` | config flow: checks that something answers |
| `GET /sysinfo` | AP info (reads `env`, among others) |
| `GET /get_ap_config` | AP settings |
| `GET /get_db?pos=N` | tag list, paged with a continuation value |
| `GET /current/<MAC>.raw` | the tag's current image (the integration decodes raw and G5 itself) |
| `POST /imgupload` | multipart: `mac`, `contentmode=25`, `dither`, `ttl` (min), `lut`, `image` (**JPEG**) |
| `POST /tag_cmd` | `mac`, `cmd` = `clear` / `refresh` / `reboot` / `scan` |
| `GET /led_flash?mac=&pattern=` | tag LED |
| `POST /save_cfg` | tag alias (`mac`, `alias`) |
| `POST /save_apcfg` | AP settings |
| `POST /reboot` | AP reboot |
| `ws://host/ws` | JSON messages `sys`, `tags` (one tag record), `logMsg`, `errMsg`, `apitem` |

Notes:
- The image arrives as a JPEG, and the AP does the dithering and encoding. So the addon needs JPEG decoding and
  dithering that match the stock AP (`makeimage.cpp`). Pillow is the likely dependency.
- `logMsg` text is parsed: the integration looks for `block request` and `reports xfer complete`. Use the same wording.
- `sys` fields read: `apstate`, `runstate`, `currtime`, `uptime`, `heap`, `recordcount`, `dbsize`, `littlefsfree`,
  `psfree`, `rssi`, `wifissid`, `wifistatus`, `temp`, `lowbattcount`, `timeoutcount`, `mac`.
- Tag fields read: `mac`, `alias`, `hwType`, `ver`, `RSSI`, `LQI`, `ch`, `batteryMv`, `temperature`, `lastseen`,
  `nextupdate`, `nextcheckin`, `pending`, `hash`, `contentMode`, `modecfgjson`, `rotate`, `lut`, `wakeupReason`,
  `capabilities`, `isexternal`, `updatecount`, `boot_count`, `checkin_count`, `block_requests`, `runtime`.
- All hubs appear to HA as **one AP**, so HA doesn't need to know there are several hubs.
- **The integration supports only one AP:** every action goes to the first non-BLE config entry
  (`get_hub_from_hass` in `util.py`). So the addon must replace the stock AP's entry rather than run beside it. To
  test next to a stock AP, disable the stock AP's entry first.
- **Real samples** from the running stock AP (`192.168.50.205`, S3 + C6, fw 3.0, 6 tags) are in `docs/ap-samples/`:
  `sysinfo`, `get_ap_config`, `get_db?pos=0` and 70 s of websocket traffic (SSID redacted).
  - `sys` is sent every ~5 s. `lowbattcount` and `timeoutcount` are only in some of them.
  - `tags` is sent on every check-in with the full tag record (the same fields as `get_db`, plus `apip`,
    `invert`, `updatelast`, `imgtype`).
  - `get_db` returned only `{"tags": [...]}` for 6 tags, so there is no continuation key with a small DB.
    Check `web.cpp` for paging.
- The current AP runs on **802.15.4 channel 11**, the same as Zigbee. Expect the new hubs on 25 and 26 to do better.

## Todo (later, not planned yet)

- **Hub with a screen:** Heemol "ESP32 C6 Development Board with 1.3" LCD" (240×240 IPS, ST7789V2 over SPI, 4 MB
  flash, about 215 SEK on Amazon.se). Discussed 16 Nov, parked by the user.
  - Fits: the hub firmware is about 880 KB of a 1.8 MB slot, and IDF's `esp_lcd` ST7789 driver is small. Draw in
    strips of a few KB instead of a 115 KB full frame.
  - Unknown: the LCD pins. Our firmware uses GPIO 0–7 (CC1101 probe), 12/13 (USB), 16/17 (UART), 22/23 (LEDs).
    Get the board's pinout first; it may need its own pin configuration. Also check where the antenna sits relative
    to the screen. Turn the backlight off after a while.
  - Step 1: hub status on the screen (online, channel, IP, tag count, activity). Firmware only.
  - Step 2 (blocked): the screen as a tag in HA, as the stock AP does with its own TFT. It needs a new host-link
    message to send an image to the hub. HA only knows tag types from upstream, and none is 240×240, so it needs an
    upstream tag type first (like PR #638 for 0x94).
- **Hub with an external antenna:** Seeed XIAO ESP32-C6 style boards (the Amazon listing is a look-alike, "Model:
  ESP32-C6", R 202-JCE066). They have an onboard antenna and a U.FL connector, selected by an RF switch. Discussed
  16 Nov: first test the Minis' range; buy these (preferably genuine Seeed, plus 2.4 GHz U.FL antennas) if range is
  short.
  - Firmware: a board option that drives the RF switch (on the XIAO, GPIO3 low = switch on, GPIO14 high = external
    antenna) and skips the CC1101 probe on GPIO 0–7, since GPIO3 is in that range. Check a clone's wiring against
    Seeed's schematic. XIAO user LED: GPIO15.
  - Possibly an addon hub option `antenna: internal|external`, sent with `SET_CONFIG`.

## Open questions

- Wi-Fi build: should a TCP disconnect reset the radio to ASCII at once, instead of after 5 s? Not needed so far.
- Is the 30 ms ACK timeout OK over Wi-Fi, or does the TCP build need a longer one?
- How do tags rank multiple APs during a scan?
- Exact field formats in the `sys`, `tags` and `get_db` JSON: copy them from `web.cpp` and `tag_db.cpp`.
