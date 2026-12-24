[![Compile on FlipperFAP](https://img.shields.io/badge/Compile%20on-FlipperFAP-FF6B00)](https://joelewis012.github.io/flipper-fap-actions/?repo=https://github.com/stewart-j/collar_tx)

# Collar TX — Flipper Zero 433.92 MHz 2-FSK Transceiver & Cloner

A modular Flipper Zero Sub-GHz application (`.fap`) for reverse-engineering, bench-testing, cloning, and transmitting the **433.92 MHz 2-FSK** protocol used by Shenzhen Smartpet `RS2-TX-H3` (`FCC ID: 2AYAF-RS2` / Bousnic RS2) receivers.

> **Bench Testing & Research Notice:** This software is intended strictly for RF protocol research, home-automation experimentation, and bench hardware testing—never for use on animals. Debug mode can transmit out-of-range intensity bytes that bypass receiver firmware safety timers and can overheat un-heatsinked boost circuitry.

---

## Features

* **Verified 2-FSK RF Layer:** Uses a custom CC1101 asynchronous 2-FSK register preset (`433.920 MHz`, `±20.63 kHz` deviation, `270.8 kHz` RX bandwidth, `+10 dBm` TX).
* **Internal & External CC1101 Support:** Built on Flipper's `subghz_devices` API. Automatically detects and powers a GPIO external CC1101 module on launch (via 5 V OTG) and falls back cleanly to the internal CC1101—with a manual `Radio` toggle row in the UI.
* **Listen (RX) & One-Press Clone:** Polarity-agnostic sliding-window 2-FSK decoder with live RSSI readout (`dBm`) that captures Remote ID, Channel, Command, Level, and Sequence Counter and clones them straight into TX mode.
* **Full 16-Channel Support:** Exposes all 16 hardware-supported channels (`CH 00` – `CH 15`) in Normal mode, plus undocumented ultra-low `Vibrate 0`.
* **Per-Command Remembered Levels:** Independently remembers the last-used level for `Shock`, `Vibrate`, `Beep`, and `Raw` commands when switching between them.
* **Pair New ID Helper:** Generates a random 24-bit Remote ID via the Flipper hardware TRNG, selects an unused channel in `CH 03` – `CH 15` (isolated from OEM `CH 01–02` remotes), and sends a 10-frame Beep pairing burst.
* **8 SD Card Profiles + On-Flipper Renaming:** Stores up to 8 named profiles plus auto-saved active state and sequence counter in `/ext/apps_data/collar_tx/profiles.txt` (`FlipperFormat`), with native Flipper `TextInput` keyboard renaming.
* **Toggleable Debug Mode:** Unlocks raw command nibbles (`0x0`–`0xF`), raw level bytes (`0–255`), and per-byte Remote ID editing (`ID B6`, `ID B7`, `ID B8`). Turning Debug off safely clamps standard command levels back into normal bounds.

---

## Project Structure

```text
collar_tx/
├── application.fam       # Flipper app manifest (v5.0)
├── collar_tx_10px.png    # 10x10 1-bit monochrome app icon
├── collar_tx_app.h       # Shared constants, structs, and command/level helpers
├── collar_tx.c           # ViewDispatcher UI, TextInput rename flow, and event loop
├── radio.h / radio.c     # CC1101 2-FSK preset, int/ext device management, TX/RX ISRs
├── profiles.h / .c       # SD card FlipperFormat persistence and pairing helpers
├── PROTOCOL.md           # Full 433.92 MHz 2-FSK protocol & firmware behavior spec
└── README.md
```

---

## Building & Installing

Requires Python 3.8+ and the official Flipper Zero micro build tool (`ufbt`).

```bash
pip install --upgrade ufbt
git clone <your-repo-url>
cd collar_tx
ufbt update --channel=release
ufbt
```

The compiled binary is generated at `dist/collar_tx.fap`.

* **Install & launch over USB** (close qFlipper first):
  ```bash
  ufbt launch
  ```
* **Manual install:** Copy `dist/collar_tx.fap` to `SD Card/apps/Sub-GHz/`.

*(If you run Momentum or Unleashed firmware, point `ufbt update` to your firmware's SDK channel/index before running `ufbt`.)*

---

## Controls

### Main TX Screen

| Input | Action |
| :--- | :--- |
| **Up / Down** | Navigate menu rows (`Listen (RX)`, `Profiles`, `Pair New ID`, `Channel`, `Command`, `Level`, `Seq`, `Radio`, `Debug`, plus `ID B6–B8` in Debug mode) |
| **Left / Right** | Adjust selected setting (hold for fast stepping: `±5` Normal Level, `±16` / `0x10` Seq, Debug Level, and ID bytes) |
| **OK (Tap / Hold)** | On parameter rows: transmit 2-FSK burst (min. 6 frames on tap, continuous while held; auto-increments `Seq` on release) |
| **OK (Tap)** | On `Listen (RX)`, `Profiles`, or `Pair New ID`: enter screen or send pairing burst |
| **Back** | Auto-save state to SD card and exit cleanly |

### Listen (RX) Screen

| Input | Action |
| :--- | :--- |
| **OK (Tap)** | Clone captured `Remote ID`, `Channel`, `Command`, `Level`, and `Seq + 1` into TX mode |
| **Back** | Stop listening and return to TX without overwriting current settings |

### Profiles Screen

| Input | Action |
| :--- | :--- |
| **Up / Down** | Select slot `1` – `8` |
| **OK (Tap)** | Load selected slot into active TX state |
| **OK (Hold)** | Rename selected slot using Flipper's on-screen keyboard (auto-saves current state first if slot is empty) |
| **Right (Tap)** | Save current TX settings into selected slot |
| **Left (Hold)** | Clear / delete selected slot |
| **Back** | Return to TX screen |

---

## SD Card Storage Format

Profiles and active session state are stored in plain-text `FlipperFormat` at:

```text
/ext/apps_data/collar_tx/profiles.txt
```

You can edit slot names directly on the Flipper (`OK` Hold on a slot) or in any text editor via qFlipper.

---

## Protocol Summary

See [`PROTOCOL.md`](PROTOCOL.md) for the complete RF specification, CC1101 register table, verified test vectors, and documented receiver firmware edge cases.
