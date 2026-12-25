# Backing up and restoring firmware

Each make target finds the serial port by itself (see [connecting.md](connecting.md)).

## 1. Back up before the first flash

```sh
make backup
```

This reads the whole 32 MB flash to `backups/sticky-<timestamp>.bin` and writes a `.sha256` next to it. It takes a few minutes. The dump includes the factory app, its settings and storage partitions, and any per-device data. Keep it somewhere outside this repo too: `backups/` is gitignored.

## 2. Restore

From your own dump (exact factory state):

```sh
make restore BACKUP=backups/sticky-20261225-210000.bin
```

From Seeed's official v1.2.0 release:

```sh
make restore-official
```

This downloads the merged image, checks its SHA-256 (`5cd55031…a2a2`), erases the flash and writes the image at 0x0. Seeed's [web flasher](https://www.seeedstudio.com/sticky/playground/official-firmware/) does the same from Chrome. Other official versions are listed in [the firmware folder](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/tree/main/firmware).

## Other open firmware

Seeed lists CrossPoint (e-reader), TRMNL (dashboards), and ESPHome or OpenDisplay (Home Assistant) in its [playground](https://www.seeedstudio.com/sticky/playground/).
