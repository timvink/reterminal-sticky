# Connecting to the Sticky

## USB

The USB-C port goes to a **CH343P USB-UART bridge**, not to the ESP32-S3's native USB. This matters in two ways:

1. **Use a data cable.** The CH343P runs on USB VBUS, and per the schematic USB power also switches the board's 3.3 V rail on. So any working data connection should make a new USB device appear (`ioreg -p IOUSB`, or System Information → USB). If nothing appears, suspect the cable first: many USB-C cables are charge-only.
2. **Plug it straight into the Mac** while debugging, not through a dock or hub.

On battery, hold the **AI button** (top) for about 3 s to power it on.

The serial port appears as one of these:

- `/dev/cu.usbmodem*`: macOS's built-in CDC-ACM driver (seen on this device, no driver install needed)
- `/dev/cu.wchusbserial*`: if WCH's CH34x driver is installed

Other devices can show up as `/dev/cu.usbmodem*` too (an LG monitor's controls do on this Mac), so [scripts/port.sh](../scripts/port.sh) picks the port by the CH343P's USB vendor ID (0x1A86). `make port` prints it. Override it with `make flash PORT=/dev/cu.xxx`.

## Download mode

The [schematic](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky/tree/main/hardware/schematics) (sheet 8) shows the standard two-transistor auto-reset circuit: the CH343P's DTR# and RTS# drive CHIP_PU (reset) and GPIO0 (boot). This means esptool can put the ESP32-S3 into its ROM bootloader without you pressing any buttons. There is no BOOT button.

This works on this device. Long reads at 921600 baud hit serial errors, so `make backup` reads in 512 KB chunks at 460800 with retries, and resumes if rerun with the same `OUT=`. `make info` checks the connection. It prints the flash chip ID and the security state, which should show secure boot and flash encryption both disabled.

## Logs

`make logs` opens the serial monitor at 115200 baud (`idf.py monitor`, which decodes crash backtraces; quit with Ctrl+]). Opening the port resets the Sticky through the auto-reset circuit, so the log starts at boot. On battery there is no log: the CH343P runs from USB power.

## Wi-Fi

The firmware joins `Meterkast` or `VinkMesh` (passwords in the vault, see [secrets.md](secrets.md)) only for as long as it needs: a weather fetch every 30 minutes by day, and a drawing. It remembers the last network's channel and access point, so a reconnect takes about a second. There is no access point, web page or over-the-air update: flash over USB.

## Power

On battery, the AI button switches the 3.3 V rail on only while it is held down. To keep it on, firmware latches it with a 74AHC1G79 flip-flop (schematic sheet 6): drive GPIO45 (PWR_HOLD, the D input) HIGH, then give GPIO46 (PWR_LOCK, the clock) a rising edge. The flip-flop runs on the 3.3 V rail it keeps enabled, so the latch survives ESP32 resets and deep sleep. To power off, clock in a LOW. The firmware latches the rail at boot and holds both pins through deep sleep.

The PCF8563's interrupt output (RTC_INTn) drives VDD_3V3_ENn, the rail's enable, directly (schematic, top sheet). So an RTC alarm or timer can switch the board on from fully off. The firmware doesn't use this: from off, only the AI button would wake it (see [power.md](power.md)).

On USB, the rail is on regardless. GPIO9 reads HIGH when USB power is present.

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
