# reTerminal Sticky

Custom firmware for the [Seeed reTerminal Sticky](https://www.seeedstudio.com/sticky/docs/en/device-guide/hardware-overview), a 3.97" magnetic e-paper note taker. It hangs by the front door and shows two boys what to wear outside and what's on this week, and draws pictures on request. [docs/spec.md](docs/spec.md) is the contract.

## Screens

| Weer: a summer day | Weer: rain |
|:-:|:-:|
| ![A bear in a t-shirt, 24°, sunny; t-shirt, shorts, sandals](docs/mockups/weer-zomer-4grey.png) | ![A dinosaur in a raincoat, 9°, rain; raincoat, boots](docs/mockups/weer-regen-4grey.png) |
| **Weer: snow** | **Weer: a mild day** |
| ![A bear in a snowsuit, -3°, snow; winter coat, hat, mittens, snow boots](docs/mockups/weer-sneeuw-4grey.png) | ![A bunny in a light jacket, 14°, sun; light jacket, shoes](docs/mockups/weer-dunne-jas-4grey.png) |
| **Agenda: today** | **Agenda: next week** |
| ![Today: holiday, a sleepover, the dentist at 14:15, football at 18:30; the week below](docs/mockups/agenda-vol-4grey.png) | ![Wednesday next week: gym and a swimming lesson](docs/mockups/agenda-volgende-week-4grey.png) |
| **Menu** | **Tekenen** |
| ![The menu: Weer, Agenda and Tekenen](docs/mockups/menu-4grey.png) | ![A microphone: hold the button and say what to draw](docs/mockups/tekenen-leeg-4grey.png) |

Rendered from the real assets by `uv run tools/generate_art.py mockups` (the Agenda's from `make preview`); more in [docs/mockups/](docs/mockups/).

## Hardware

| Part | Spec |
|---|---|
| SoC | ESP32-S3R8: dual-core LX7 at 240 MHz, Wi-Fi 4 (2.4 GHz), BLE 5.0 |
| Memory | 32 MB QSPI flash, 8 MB octal PSRAM |
| Screen | 3.97" e-paper, 800×480, 235 ppi, black/white plus 4-level grayscale, partial refresh. The controller is an SSD1677 (v1 boards, this one) or SSD2677 (v2 boards); the firmware handles both. |
| Touch | GT911 capacitive (I2C0: SDA 3, SCL 2) |
| Temperature/humidity | Sensirion SHT40, I2C 0x44 |
| IMU | LSM6DS3TR-C 6-axis, I2C 0x6A |
| RTC | PCF8563, I2C 0x51 |
| Battery | 750 mAh. Fuel gauge BQ27220 (I2C 0x55), charger BQ25616 |
| Audio | PDM microphone, buzzer |
| Buttons | AI/OK/power (GPIO4), up (GPIO5), down (GPIO6), plus a reset hole |
| Storage | microSD slot |
| USB | USB-C through a CH343P USB-UART bridge (not native USB) |
| Size | 106 × 65.5 × 7.3 mm, 70 g |

The SHT40, IMU, RTC and fuel gauge share I2C1 (SDA GPIO1, SCL GPIO0). The full pin map is in [docs/connecting.md](docs/connecting.md#pin-map).

## Firmware

ESP-IDF C++ in [firmware/](firmware/), built on Seeed's open [ESP-IDF examples](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/tree/main/examples/esp-idf) (see [firmware/components/README.md](firmware/components/README.md)).

- **Weer** (default): a character dressed for the weather in Haarlem, the clothes to wear with their Dutch names, the time, the date, the temperature, and the weather now and later today (Open-Meteo, fetched every hour by day).
- **Agenda**: the family calendar ("Familie" in Nextcloud), served by the same homelab service: today's events with an icon each, and the week at a glance; tap a day, or the arrow for next week. Fetched every half hour by day; the last one is kept on the device.
- **Tekenen**: hold the AI button and say what to draw; the homelab's drawing service (`sticky-drawings` in the homelab repo) turns it into a black-and-white artwork in a bold style (linocut, ink brush, comic, ...). The last 10 are kept on the device.
- Press a button for the menu. The app chosen there stays on the screen, also while it sleeps. Touch works while it is awake; in deep sleep only the buttons wake it.

It sleeps between screen updates; [docs/power.md](docs/power.md) has the schedule, the measurements and the battery budget. The pictures in [assets/](assets/) and the Nunito font are converted at build time; [docs/weer-layout.md](docs/weer-layout.md) is the layout. The official Pokémon artwork is not in the repo: `uv run tools/generate_art.py official` adds Pikachu, Bulbasaur and Squirtle to the rotation of a local build.

## Quick start

Secrets come from the rbw vault at build time and are never kept in the repo (see [docs/secrets.md](docs/secrets.md)).

```sh
make idf        # once: install the pinned ESP-IDF (v5.4.5) in ~/.local/share/esp-idf
make backup     # once: dump the factory flash to backups/
make flash      # build and flash over USB
make logs       # USB logs (opening the port resets the Sticky)
make test       # unit tests of the logic, on the Mac
```

To test Tekenen against a drawing service on this Mac: `make flash DRAWINGS_URL=http://<mac-ip>:8787`. To go back to stock, see [docs/firmware.md](docs/firmware.md).
