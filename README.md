# ESPHome Yamaha LSX-70 Two-Way Bridge

A custom ESPHome external component for full **two-way Bluetooth Classic (SPP)** control and real-time telemetry of the **Yamaha Relit LSX-70** speaker & ambient lamp in Home Assistant using an ESP32.

It implements the reverse-engineered **Yamaha DTA Controller** binary serial protocol (`CC AA ...`) including the full handshake, acknowledgments (`ACK`), unsolicited state pushes, clock synchronization, and battery/charging telemetry.

## Features
- **Full Two-Way Light Control (`light`):** Turn the lamp ON/OFF and adjust all 5 native brightness levels (`1–5`). Physical button presses on the speaker immediately update Home Assistant state and brightness.
- **Audio Power Control (`switch` -> `audio_power`):** Two-way ON / Standby control of the speaker audio amplifier.
- **Bluetooth Disconnect Switch (`switch` -> `bluetooth_connection`):** Cleanly disconnects the ESP32 from the speaker and pauses auto-reconnect so you can pair/stream Bluetooth audio from your phone or another device. Turning it back ON immediately reconnects and resyncs full state.
- **Volume Control (`number`):** Two-way volume control (`0–60`), including real-time updates when pressing physical volume buttons on the speaker.
- **Battery & Charging Telemetry (`sensor` / `binary_sensor`):** Real-time battery level (`0–100%` in 10% steps) and AC charger / charging status pushed directly by the LSX-70.
- **Bluetooth Connection Sensor (`binary_sensor`):** Live SPP link state.
- **Automatic Clock Sync (`time_id`):** Synchronizes the speaker's internal clock with Home Assistant on connect (useful for built-in Smart Timers).
- **Bluetooth Sleep Protection (`keep_bt_alive`):** On the LSX-70, turning off *both* light and audio at the same time powers down the speaker's Bluetooth radio completely. With `keep_bt_alive: true` (default), turning off the light while audio is off wakes audio first, and turning off audio while the light is off is blocked so you never accidentally lose remote control.

## Requirements
1. **Classic ESP32 Board:** Requires Bluetooth Classic (BR/EDR + SPP). ESP8266 and BLE-only chips (ESP32-C3/C6/S2/S3) are **not** supported.
2. **ESP-IDF Framework:** Uses native ESP-IDF Bluedroid SPP (`esp-idf` framework).
3. **Custom Partition Table:** Bluetooth Classic firmware is larger than the default OTA partition. Place [`partitions_custom.csv`](partitions_custom.csv) in your ESPHome configuration folder.

## Installation & Configuration

Load directly from GitHub via `external_components` — see [`example.yaml`](example.yaml) for a complete ready-to-use configuration:

```yaml
external_components:
  - source: github://kleju00/esphome-yamaha-lsx

time:
  - platform: homeassistant
    id: ha_time

yamaha_lsx:
  id: yamaha_hub
  mac_address: "00:1F:47:XX:XX:XX"
  time_id: ha_time
  keep_bt_alive: true

light:
  - platform: yamaha_lsx
    yamaha_lsx_id: yamaha_hub
    name: "Light"

switch:
  - platform: yamaha_lsx
    yamaha_lsx_id: yamaha_hub
    audio_power:
      name: "Audio Power"
    bluetooth_connection:
      name: "Bluetooth Connection"

number:
  - platform: yamaha_lsx
    yamaha_lsx_id: yamaha_hub
    name: "Volume"

sensor:
  - platform: yamaha_lsx
    yamaha_lsx_id: yamaha_hub
    battery_level:
      name: "Battery"

binary_sensor:
  - platform: yamaha_lsx
    yamaha_lsx_id: yamaha_hub
    connected:
      name: "Bluetooth Connected"
    charging:
      name: "Charging"
```

## Protocol Summary (Yamaha DTA Controller SPP)

All frames follow `CC AA <LEN> <GROUP> <CMD> [PARAMS...] <CHECKSUM>`, where `CHECKSUM = (~sum(LEN..last_param) + 1) & 0xFF`:

| Group / Cmd | Direction | Meaning |
|---|---|---|
| `00 00 <G> <C> 00` | Both | ACK for received frame `<G> <C>` |
| `00 01 ...` | RX | Speaker Hello (model `01 70` + MAC) |
| `00 02 02 10 00 00 01 02 06 00` | TX | Client Hello (triggers full state dump) |
| `00 03` | Both | End of initial state sync |
| `01 01 <01\|02>` | Both | Audio Power (`02` = ON, `01` = Standby) |
| `01 02 <min> <max>` | RX | Volume range (`00 3C` = `0..60`) |
| `01 03 <00..3C>` | Both | Volume level (`0..60`) |
| `20 01 <YY MM DD hh mm ss dow>` | TX | Clock sync (`dow`: `0` = Sun .. `6` = Sat) |
| `20 02 <lvl> <chg>` | RX | Battery (`lvl`: `0..10` = `0..100%`, `chg`: `0` = battery, `1` = charging) |
| `23 01 <00\|01>` | Both | Light power (`00` = OFF, `01` = ON) |
| `23 02 <min> <max>` | RX | Brightness range (`01 05` = `1..5`) |
| `23 04 <01..05>` | Both | Light brightness level (`1..5`) |

## Finding Your Speaker's MAC Address
Pair the Yamaha LSX-70 with a smartphone and inspect its Bluetooth device details, or scan nearby Bluetooth Classic devices with a Bluetooth scanner app (Yamaha LSX-70 modules typically start with `00:1F:47:...`).

## Hardware Overview
Designed for the **Yamaha LSX-70 Relit** Bluetooth speaker & ambient lamp:

<img width="650" height="350" alt="Yamaha LSX-70 Relit" src="https://github.com/user-attachments/assets/14e5a641-86a1-412e-b666-e56cb22ce9d0" />
