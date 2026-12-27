# reTerminal Sticky

Custom firmware for the [Seeed reTerminal Sticky](https://www.seeedstudio.com/sticky/docs/en/device-guide/hardware-overview), a 3.97" magnetic e-paper note taker. The first firmware shows a Pokémon that changes with the room temperature.

## Hardware

| Part | Spec |
|---|---|
| SoC | ESP32-S3R8: dual-core LX7 at 240 MHz, Wi-Fi 4 (2.4 GHz), BLE 5.0 |
| Memory | 32 MB QSPI flash, 8 MB octal PSRAM |
| Screen | 3.97" e-paper, 800×480, 235 ppi, black/white plus 4-level grayscale, partial refresh. The controller is an SSD1677 (v1 boards) or SSD2677 (v2 boards). |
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

## Firmware: Pokémon thermometer

[firmware/pokemon-temp.yaml](firmware/pokemon-temp.yaml) is an ESPHome config. It reads the SHT40 every minute and redraws the screen when the temperature moves by 0.3 °C or more. The AI button forces a redraw.

| Temperature | Pokémon |
|---|---|
| < 15 °C | Spheal |
| 15–18 °C | Piplup |
| 18–21 °C | Bulbasaur |
| 21–24 °C | Pikachu |
| 24–27 °C | Charmander |
| ≥ 27 °C | Charizard |

It connects to whichever of `Meterkast` or `VinkMesh` is in range. If neither is, it opens a `Sticky Setup` access point where you can enter another network. Once on Wi-Fi, it serves a status page at http://sticky.local and takes updates over the air.

The artwork is downloaded from [PokéAPI](https://github.com/PokeAPI/sprites) at build time and is not stored in this repo.

## Quick start

Secrets come from the rbw vault at build time and are never kept in the repo (see [docs/secrets.md](docs/secrets.md)).

```sh
make backup     # once: dump the factory flash to backups/
make flash      # build and flash over USB
make logs       # USB logs (or open http://sticky.local)
make ota        # later updates over Wi-Fi
```

To go back to stock, see [docs/firmware.md](docs/firmware.md).
