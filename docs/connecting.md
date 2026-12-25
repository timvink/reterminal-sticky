# Connecting to the Sticky

## USB

The USB-C port goes to a **CH343P USB-UART bridge**, not to the ESP32-S3's native USB. This matters in two ways:

1. **Use a data cable.** If the Mac lists no new USB device at all (`ioreg -p IOUSB` or System Information → USB), the cable is probably charge-only. A powered-off Sticky still shows the CH343P, because the bridge runs on USB power.
2. **Plug it straight into the Mac** while debugging. Some docks and hubs drop the bridge.

To power the device on, hold the **AI button** (top) for about 3 s.

The serial port appears as one of these:

- `/dev/cu.usbmodem*`: macOS's built-in CDC-ACM driver
- `/dev/cu.wchusbserial*`: if WCH's CH34x driver is installed

`make port` prints the one it finds. Override it with `make flash PORT=/dev/cu.xxx`.

## Download mode

No button combination is needed. esptool resets the ESP32-S3 into its ROM bootloader through the bridge's DTR/RTS lines. `make info` checks that this works: it prints the flash chip ID and the security state, which should show secure boot and flash encryption both disabled.

Seeed doesn't document a manual boot-mode method. If auto-reset fails, check BOOT/GPIO0 in the [schematic](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/tree/main/hardware/schematics) before trying button combinations.

## Wi-Fi

After the first USB flash, the device joins `Meterkast` or `VinkMesh` and is reachable as `sticky.local`:

- http://sticky.local: live temperature and humidity, plus logs
- `make ota`: flash over Wi-Fi
- `make logs`: logs over Wi-Fi when no USB port is found

With no known network in range, it opens the access point `Sticky Setup`. The password is `fallback_ap_password` in `firmware/secrets.yaml`. Join it and enter new Wi-Fi credentials in the page that opens.

## Power

GPIO45 (power hold) and GPIO46 (power lock) must be driven HIGH, or the board switches off on battery as soon as the AI button is released. The firmware does this at boot. GPIO9 reads HIGH when USB power is present.

## Pin map

From Seeed's [`pin_config.h`](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/blob/main/examples/esp-idf/peripherals/main/pin_config.h).

| Function | GPIO |
|---|---|
| E-paper SPI: SCK / MOSI / MISO | 13 / 14 / 12 (shared with SD) |
| E-paper CS / DC / RST / BUSY | 15 / 16 / 17 / 18 |
| E-paper power enable | 47 |
| I2C1 SDA / SCL (SHT40, IMU, RTC, fuel gauge) | 1 / 0 |
| I2C0 SDA / SCL (GT911 touch) | 3 / 2 |
| Touch INT / RST / power enable | 21 / 41 / 42 |
| IMU INT | 7 |
| Buttons: AI/power, up, down (active low) | 4, 5, 6 |
| Buzzer (PWM) | 48 |
| PDM mic CLK / DATA / power enable | 19 / 20 / 38 |
| SD CS / power enable / card detect | 8 / 10 / 11 |
| Power hold / power lock | 45 / 46 |
| External power detect | 9 |
| Charger enable (active low) | 39 |
| UART TX / RX (CH343P) | 43 / 44 |
