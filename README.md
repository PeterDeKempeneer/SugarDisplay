<img width="970" height="768" alt="image" src="https://github.com/user-attachments/assets/c7899797-c4a1-4f6e-8063-cfc11e2dcf30" /># SugarDisplay

A bedside/desk blood glucose monitor firmware for **ESP32-S3 3.5" 320×480 IPS Capacitive Touch** displays, pulling live CGM data from **Nightscout**.

## Features

- **Large Across-the-Room Readout:** Custom 88 px anti-aliased numeric font (`font_sugar_88`), color-coded for Urgent Low, Low, In Range, High, Urgent High, and Stale data.
- **Vector Trend Arrows & Delta:** Crisp anti-aliased arrows for all 7 Nightscout directions, plus glucose delta and optional IOB / COB from `/api/v1/devicestatus.json`.
- **Interactive History Graph:** 480×320 landscape CGM plot with shaded target zone, dashed alarm lines, sensor-gap handling, and touch-selectable **3H / 6H / 12H / 24H** timeframes.
- **Auto-Detected Nightscout Settings:** Reads `/api/v1/status.json` to auto-detect `mmol/L` vs `mg/dL` and thresholds (can be overridden on-screen or in the Web UI).
- **Zero-Code Setup:** Built-in Wi-Fi **Captive Portal** (`SugarDisplay-Setup` → `http://192.168.4.1`) on first boot, plus an always-on Web UI at `http://sugardisplay.local`. Supports public Nightscout sites, readable access tokens (`?token=...`), and `API_SECRET` (SHA-1 header).
- **Alerts & Night Mode:** Onboard I²S speaker chimes for urgent low/high alerts, on-screen 15-minute snooze, quiet hours, automatic PWM night dimming (tap to wake), and instant 180° screen flip.

---

## Supported Hardware

### Primary Target (`jc3248w535` — Default)
- **Board:** **Guition / Jingcai JC3248W535C** (ESP32-S3-WROOM-1-N16R8, 16 MB Flash, 8 MB OPI PSRAM)
- **Display:** 3.5" 320×480 IPS LCD — **AXS15231B** over QSPI (`CS=45, SCK=47, D0=21, D1=48, D2=40, D3=39, BL=1`)
- **Touch:** **AXS15231B** capacitive touch over I²C (`SDA=4, SCL=8, INT=3, ADDR=0x3B`)
- **Audio:** Onboard I²S amplifier & speaker (`BCLK=42, LRC=2, DOUT=41`)
- **Power:** USB-C (optional 3.7 V single-cell LiPo via 2-pin JST 1.25 mm connector; double-check polarity before connecting)

### Secondary Profile (`st7796_spi`)
- Generic **ESP32-S3 3.5" 320×480 ST7796 (SPI) + FT6336U (I²C)** boards (16 MB Flash / 8 MB OPI PSRAM).
- Verify pin assignments in `include/board_config.h` and build with `-e st7796_spi`.

---

## Installation & Flashing

### Option 1: PlatformIO CLI (Recommended — no IDE required)
1. Install [Python 3](https://www.python.org/downloads/) and PlatformIO CLI:
   ```bash
   pip install -U platformio
   ```
2. Clone this repository and connect your ESP32-S3 board over USB-C:
   ```bash
   git clone <your-repo-url>
   cd SugarDisplay
   ```
3. Build and flash:
   ```bash
   pio run -e jc3248w535 -t upload
   ```
   *(If your system doesn't put `pio` on PATH, run `python -m platformio run -e jc3248w535 -t upload`. If flashing doesn't connect automatically, hold **BOOT**, tap **RESET**, release **BOOT**, then run the upload command again.)*

### Option 2: VS Code + PlatformIO IDE
1. Install [Visual Studio Code](https://code.visualstudio.com/) and the **PlatformIO IDE** extension.
2. Open the cloned `SugarDisplay` folder in VS Code.
3. Connect the ESP32-S3 via USB-C and click **PlatformIO: Upload** (`→`) in the bottom status bar.

---

## First-Time Setup

1. Power on the display — it starts a setup hotspot named **`SugarDisplay-Setup`**.
2. Connect your phone or PC to **`SugarDisplay-Setup`** (stay connected if warned about no internet) and open **`http://192.168.4.1`**.
3. Select your home Wi-Fi network and enter your Wi-Fi password.
4. Enter your **Nightscout URL** (e.g. `https://your-site.nightscoutpro.com`), choose your authentication mode if needed (**None**, **Readable Access Token**, or **API_SECRET**), and pick your **Timezone**.
5. Tap **Save & Apply**. The display joins your Wi-Fi, syncs time via NTP, and loads your live glucose graph.

After setup, you can revisit the Web UI anytime from your home network at **`http://sugardisplay.local`** (or the IP address shown under the on-screen **⚙ Settings** menu).
