# Wireless Battery Pro

> [!IMPORTANT]
> **New version available:** **[PiggyBar](https://github.com/artemka121212/PiggyBar)** is now the new version and successor of this project (featuring integrated wireless peripheral battery monitoring alongside live CPU/GPU telemetry, taskbar controls, and more).

**[English](README.md) · [Русский](README.ru.md) · [中文](README.zh-CN.md)**

> - **EN:** Lightweight native C++/Win32 taskbar & flyout battery monitor for wireless mice, keyboards, headsets, controllers, earbuds, and linked phones — zero background services or telemetry.
> - **RU:** Лёгкий нативный C++/Win32 монитор заряда беспроводных мышей, клавиатур, гарнитур, геймпадов и наушников на панели задач Windows и во всплывающей панели — без фоновых служб и телеметрии.
> - **ZH:** 轻量级原生 C++/Win32 Windows 任务栏与弹出面板无线外设电量监控工具，支持无线鼠标、键盘、耳机、手柄和手机，无需后台服务，无任何遥测。

Battery levels of your wireless mouse, headset, keyboard, controller, earbuds, and linked phone — right on the Windows taskbar, with a modern Windows 11 flyout, live drain/charge analytics, and zero background services or telemetry.

![Wireless Battery Pro on the taskbar](docs/screenshot.png)

> **Just want it working?** Download **[WirelessBattery-Setup](https://github.com/artemka121212/WirelessBatteryPro/releases/latest)** (or the portable zip) from the latest release and run it. No admin rights, runtimes, or vendor bloatware required.

---

## Features

- **Tiny & Native**: Pure C++ / Win32 (`WirelessBattery.exe`), zero .NET/Electron runtime, no background Windows service, and zero network telemetry.
- **No Vendor Bloatware Needed**: Talks directly to devices over HID, Bluetooth, BLE, RFCOMM, or Windows APIs. G HUB, Synapse, iCUE, GG, and NGenuity can stay closed.
- **Taskbar Widget + Micro Progress Bars**: Shows device icons and `%` next to the system tray with an optional 2 px colored battery bar under each device (green / amber / red / cyan when charging), light/dark theme adaptation, DPI scaling, and optional background plate for transparent taskbar themes (e.g. Windhawk Taskbar Styler).
- **Tray-Icon Mode**: Automatic fallback (or user-selectable) individual tray icons with crisp rendered percentage and bar.
- **Interactive Flyout Panel (Left-Click)**:
  - Device cards with real-time freshness timer (*Updated just now / X s ago*), mV voltage readout (when reported), progress bar, and sparkline history chart with area fill.
  - **Right-click any card** for quick actions: rename device, hide device, copy full telemetry to clipboard, or add `VID:PID` to `IgnoreDevices`.
  - Press `F5` to force-refresh or `Esc` to close.
- **Smart Battery Analytics**: Local session tracking (`data/battery_history.tsv` next to the executable) with OLS linear regression, 100% plateau trimming, noise filtering, discharge rate (`%/h`), and estimated time remaining or time to full charge.
- **Custom Device Naming**: Rename any device from the tray menu or card menu (`HKCU\Software\WirelessBattery\DeviceNames`).
- **Smart Alerts**: Configurable low-battery threshold (`10%`, `15%`, `20%`, `25%`), critical alert at `10%`, and optional **100% full-charge notification** (`FullChargeNotify`).
- **Configurable Polling & Bluetooth HID Support**: Choose polling interval (`15s`, `30s`, `60s`, `2m`, `5m`), resolve Windows Bluetooth FriendlyNames for Bluetooth HID devices, and keep sleeping peripherals visible cleanly.
- **Automation-Friendly CLI**: `--list`, `--json` (includes `drainPerHour` & `estMinutesLeft`), `--dump` (HID descriptor diagnostic), and `--quit`.

---

## Supported Devices

| Brand / Category | Supported Hardware & Protocols |
|---|---|
| **Logitech** | Unifying, Bolt, Lightspeed (incl. PRO X3 SUPERSTRIKE `046D:C54F`) & Nano mice/keyboards over USB or BT (HID++ 1.0/2.0); G533, G535, G633/G635/G733/G933/G935, G PRO/PRO X, G435 (`046D:0ADF`) |
| **Razer** | Wireless mice, keyboards & dongles; BlackShark V2 HyperSpeed / V2 Pro (2023) / V3 / V3 Pro / V3 X; Barracuda X (2022) (`1532:0550`) |
| **SteelSeries** | Arctis 1/7/7+/9/Pro/Pro Wireless, Arctis Nova 3P/5/7/7X/7P/Pro Wireless (`1038:225D`), GameBuds; Aerox 3/5/9 Wireless, Prime Wireless, Rival 3 Wireless Gen 2, Rival 650, Rival Pro |
| **Corsair** | Void / Void Pro / Void Elite / HS70 / HS80; Bragi devices (Virtuoso, Void V2, HS80 MAX, Slipstream mice & keyboards incl. `1B1C:2B00` and `1B1C:1BDC`) |
| **HyperX** | Cloud II Wireless, Cloud II Core, Cloud III Wireless, Cloud III S Wireless, Cloud Alpha / Alpha 2 Wireless, Cloud Flight / Flight S, Cloud Stinger Core Wireless |
| **ASUS ROG** | Strix Scope II 96 (RX), Azoth, Falchion keyboards; Keris, Harpe, Gladius, Chakram, Spatha, Pugio, Strix Impact mice; ROG Pelta headset; Omni Receiver |
| **Glorious / Hitscan / G-Wolves** | Glorious Model O / O- / D / D- / O 2 / D 2 PRO; Hitscan Hyperlight X / N; G-Wolves Fenrir / HTX / HTS / HSK / HTR / Lycan / WARG / VUK |
| **Kysona / Pulsar / ATK / VXE / MCHOSE / LAMZU** | Kysona, Pulsar (incl. X2 V3 / X2 V3 eS), ATK / VXE (Dragonfly R1, F1, NK NANO `373B:1216`, N9 Pro/Ultra), LAMZU (Maya/Thorn/Atlantis/Inca/Paro), MCHOSE (L7/M7/A7/K7/G3 V2 & M HUB keyboards) |
| **Keychron / Endgame / WLMouse / VAXEE / ZOWIE** | Keychron mice (2.4G / 4K / 8K / Nape Pro) & BT/USB-C keyboards; Endgame Gear OP1w 4k / XM2w 4k; WLMouse Beast X / YING / Sword X; VAXEE 4K / NP-01S V2; ZOWIE EC-CW / DW / U2 |
| **Redragon / Rapoo / Delux / Ajazz / Attack Shark / Others** | Redragon (Compx & Areson `25A7`), Rapoo VT (Nordic 54L & legacy `BB`), Motospeed / Delux / Ajazz / Attack Shark (Rongyuan & Xenta), Incott, Wraith W1, Ninjutso Sora V2, Sprime PM1, DAREU EM901X, Cooler Master MM712/MM731, Fantech Helios Go XD5, Royal Kludge MG6 Pro, AULA & SONiX 2.4G keyboards |
| **Audio & Earbuds** | Apple AirPods / Beats (BLE proximity pairing), Samsung Galaxy Buds family (RFCOMM SPP), Sony INZONE H5 / H9 II / Buds, Jabra Link 380/390, JBL Quantum 520–950, Fractal Design Scape, MOONDROP GM01 Pro, plus all headsets supported by bundled [HeadsetControl](https://github.com/Sapd/HeadsetControl) |
| **Controllers & Phones** | PlayStation DualShock 4 / DualSense / DualSense Edge, Steam Controller, Xbox controllers (WinRT WGI % + XInput fallback), GameSir (Nova / G7 Pro / Cyclone 2), Flydigi Vader 5 Pro, Android phones via Microsoft Phone Link |
| **Universal Fallbacks** | Any Bluetooth / BLE device reporting battery in Windows Settings, plus any standard HID Battery Strength device (`0x06/0x20`, `0x85/0x65`) |

---

## Install

### Option 1 — Prebuilt Release (Recommended)
1. Download **`WirelessBattery-Setup-<version>.exe`** or **`WirelessBattery-<version>-portable.zip`** from the [latest release](https://github.com/artemka121212/WirelessBatteryPro/releases/latest).
2. Run the installer (user-scope by default, no administrator rights needed) or unzip the portable archive and run `WirelessBattery.exe`.

### Option 2 — PowerShell Install / Uninstall Scripts
If you built locally or extracted a portable folder containing `WirelessBattery.exe`:

```powershell
# Install defaults in HKCU, register autostart, and launch
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-WirelessBatteryPro.ps1

# Stop, remove autostart, and clean registry settings
powershell -NoProfile -ExecutionPolicy Bypass -File .\Uninstall-WirelessBatteryPro.ps1
```

### Notes
- **SmartScreen**: Unsigned builds may trigger Windows SmartScreen (*More info → Run anyway*), or you can build from source yourself.
- **Ignore problematic devices**: Add comma-separated `VID:PID` pairs to `HKCU\Software\WirelessBattery\IgnoreDevices` (or right-click a card → *Игнорировать устройство*). Drawing tablets are skipped automatically.
- **Tray-icon mode on Windows 11**: If individual tray icons sit in the `^` overflow, pin them under *Settings → Personalization → Taskbar → Other system tray icons*.

---

## Command Line

```text
WirelessBattery.exe --list   # print detected devices and battery levels, then exit
WirelessBattery.exe --json   # print JSON array with battery %, mV, and drain/charge analytics
WirelessBattery.exe --dump   # print all HID collections (useful when diagnosing new devices)
WirelessBattery.exe --quit   # gracefully close the running instance
```

---

## Build from Source

### Option A — MSVC (Visual Studio 2022 / Build Tools + Windows 10/11 SDK)
No external dependencies required:

```bat
build-msvc.bat        & rem builds WirelessBattery.exe
build-msvc.bat test   & rem builds and runs all 10 unit test suites
```

### Option B — MinGW-w64 / MSYS2
Install `mingw-w64-x86_64-gcc` and `make`, then run:

```bat
make          & rem or build.bat
make test
```

> `WirelessBattery.exe` works standalone. Placing `headsetcontrol.exe` alongside it (or on `PATH`) enables extra headset support.

---

## Linux (Experimental)

A Linux hidraw + GTK4 StatusNotifierItem build is included under `linux/` and `src/linux/`:

```sh
./build-linux.sh
./build-linux.sh test
./wireless-battery --list
```

See `linux/99-wireless-battery.rules` for udev permissions.

---

## Privacy & Security

- **100% Local**: No internet requests, no analytics/telemetry uploads, and no background services.
- **Read-Only Hardware Queries**: Drivers only issue read-only battery/status queries and never alter device DPI, RGB, macros, or firmware.
- **User-Scope Storage**: Settings reside in `HKCU\Software\WirelessBattery`, and local battery sparkline history is stored strictly on your machine in `data\battery_history.tsv` (excluded from Git).

---

## Credits & License

Based on [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) and [HeadsetControl](https://github.com/Sapd/HeadsetControl), with protocol research from OpenRazer, Solaar, `hid-kysona`, `hid-playstation`, SDL, G-Helper, GalaxyBudsClient, and the open-source peripheral community.

Licensed under the **[GNU General Public License v3.0 or later](LICENSE)**.
