# 433.92 MHz 2-FSK Collar RF Protocol Specification (`2AYAF-RS2` / `RS2-TX-H3`)

## 1. Hardware & RF Physical Layer

* **Reference Hardware:** `RS2-TX-H3` transmitter platform (FCC ID: `2AYAF-RS2`) using a **CMOSTEK CMT2119C** (`119C`) Sub-1 GHz RF transmitter IC with a `26.000 MHz` crystal
* **Carrier Frequency:** `433.920 MHz` nominal (nearby offsets within `±20 kHz` accepted; `433.920 MHz` optimal)
* **Modulation:** **2-FSK** (constant-envelope FM; OOK/ASK will **not** trigger the collar)
* **Frequency Deviation:** `±20 kHz` nominal (`±20.63 kHz` optimal; `±15.9 kHz` to `±25.4 kHz` accepted; `±31.7 kHz` and above rejected by the collar's IF filter)
* **Occupied Bandwidth:** `56.10 kHz` (-20 dB bandwidth) / `60.098 kHz` (99% OBW)
* **Line Encoding:** Pulse Distance Modulation (PDM) over asynchronous 2-FSK, **MSB-first**
* **Nominal Pulse Timing:**
  * **Frame Sync:** `1240 µs HIGH`, `160 µs LOW`
  * **Bit `0`:** `250 µs HIGH`, `160 µs LOW` (total period `410 µs`)
  * **Bit `1`:** `250 µs HIGH`, `360 µs LOW` (total period `610 µs`)
  * **End-of-Burst Stop Pulse:** `250 µs HIGH`, `≥ 2000 µs LOW`
* **Burst Behavior:** At least **6 identical frames** back-to-back separated only by the sync pulse (continuous while held), sharing the same sequence byte `B4`.

## 2. Packet Structure (11 Bytes / 88 Bits, MSB-First)

| Byte | Value / Range | Field | Description |
| :--- | :--- | :--- | :--- |
| `B0–B1` | `0x55 0x55` | Preamble | Alternating bits for AGC/AFC settling |
| `B2–B3` | `0x74 0xA5` | Sync Header | Constant 16-bit protocol identifier |
| `B4` | `0x00–0xFF` | Sequence Counter | Incremented per press by OEM remote (not enforced by collar) |
| `B5` | `0x[Ch][Cmd]` | Channel & Command | Upper nibble = Channel (`0x0–0xF`); lower nibble = Command |
| `B6–B8` | `0x000000–0xFFFFFF` | Remote ID | Static 24-bit paired ID (unrestricted address space) |
| `B9` | `0x00–0xFF` | Level / Tone | Unsigned intensity or tone index |
| `B10` | `0x00–0xFF` | Checksum | `(uint8_t)(B2 + B3 + B4 + B5 + B6 + B7 + B8 + B9)` |

## 3. Verified Collar Firmware Behaviors

* **Channels (`B5` upper nibble):** All **16 channels (`0x0`–`0xF`)** pair and operate independently, even though the OEM remote only exposes `1` and `2`.
* **Commands (`B5` lower nibble):** Strict whitelist of `0x1` (**Vibrate**), `0x3` (**Shock**), and `0x4` (**Beep**). All other nibbles are ignored.
* **Remote ID (`B6–B8`):** Full 24-bit range (`0x000000`–`0xFFFFFF`) accepted during pairing and operation.
* **Sequence Counter (`B4`):** No rolling-code enforcement on the collar; repeating, stepping back, or jumping forward all activate the collar normally.
* **Level Edge Cases (`B9`):**
  * **Vibrate (`0x1`):** Standard `1–16`; `0` produces an undocumented ultra-low intensity weaker than `1`; `17–255` clamps to `16`.
  * **Beep (`0x4`):** Standard `1–8` (`H1–H8`); `0` matches `H2`; `9–255` clamps to `H8`.
  * **Shock (`0x3`):** Standard `1–99` (10 s continuous hold cutoff); `0` matches `1`; **`100–255` triggers a firmware bounds-check bug** (~5 s continuous shock on a tap, bypasses the 10 s cutoff when held). Always clamp Shock to `1–99` in normal operation.

## 4. Verified Test Vectors

| Packet (Hex) | CH | Command | Level | Seq | Remote ID | Checksum |
| :--- | :---: | :--- | :---: | :---: | :---: | :---: |
| `55 55 74 A5 04 21 34 C3 42 10 87` | 2 | Vibrate | 16 (`0x10`) | 4 | `34C342` | `0x87` |
| `55 55 74 A5 56 23 34 C3 42 01 CC` | 2 | Shock | 1 (`0x01`) | 86 | `34C342` | `0xCC` |
| `55 55 74 A5 57 23 34 C3 42 14 E0` | 2 | Shock | 20 (`0x14`) | 87 | `34C342` | `0xE0` |
| `55 55 74 A5 5A 24 34 C3 42 01 D1` | 2 | Beep | 1 (`H1`) | 90 | `34C342` | `0xD1` |
| `55 55 74 A5 01 13 34 C3 42 01 67` | 1 | Shock | 1 (`0x01`) | 1 | `34C342` | `0x67` |
