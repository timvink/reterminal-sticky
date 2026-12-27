# Power

The Sticky runs on a 750 mAh battery and should last two weeks per charge: about 50 mAh a day, or 2.2 mA on average. This page has what was measured on the device (a v1 board with an SSD1677 panel), the sleep design that follows from it, and the budget.

## How it was measured

The BQ27220 fuel gauge measures the battery current itself. Its stock profile assumes a 10 mΩ sense resistor, but the board has 100 mΩ (R46; Seeed's `demo_battery.cpp` says the same), so its mA and mAh registers read ten times too high. Divided by ten they give 0.1 mA resolution. On USB the charger feeds the system and charges the battery, so only runs on battery say anything about consumption, and there are no logs then: the CH343P runs from USB power.

So the spike firmware (`make flash SPIKE=1`, [firmware/main/spike.cpp](../firmware/main/spike.cpp)) shows its instructions on the screen and keeps its results in NVS until USB is back. The app firmware also writes the battery's charge to NVS once an hour; `make logs` after a day on battery prints the average current per hour, which is the real-world check of the budget below.

## Measured

| What | Result |
|---|---|
| Panel controller | SSD1677 (v1): no answer to the SSD2677's ID command, BUSY low 10 ms after reset |
| Full refresh, 4 greys | 1.46 s |
| Full refresh, black and white | 1.83 s |
| Partial refresh (black and white) | 0.75 s, also right after a deep-sleep wake |
| Wake from deep sleep to `app_main` | 0.22 s (with boot logs; the app firmware prints fewer) |
| Partial refresh after deep sleep | Works: the previous frame is drawn again from state kept in RTC memory and sent with the new one, so the controller needs nothing from before the sleep. During the guided session the instruction screens changed this way after each wake. |
| Touch wakes deep sleep (GT911 powered, its INT on GPIO21) | Yes. INT is active low (GT911 config 0x804D), so it joins the buttons on ext1 (one level for all pins). The INT line must be idle when sleep starts, or the chip wakes at once: the firmware clears the GT911's status and waits for INT to stay high. |
| Touch wakes deep sleep in GT911 gesture mode | No: entering gesture mode asserts INT, so the chip woke at once. Not pursued. |
| Battery current, deep sleep, touch rail off | measured on 27 Dec, not yet read back from the device |
| Battery current, deep sleep, touch powered | measured on 27 Dec, not yet read back from the device |
| Battery current, deep sleep, touch in gesture mode | measured on 27 Dec, not yet read back from the device |

The spike held SD_CS high while the SD card's rail was off; R34 (10K) then feeds about 0.33 mA into that rail, and the PCF8563's 32 kHz clock output into its 10K pull-up may add 0.16 mA. The app firmware drives SD_CS low and switches the clock output off, so its floor is lower than the spike's deep-sleep figures by up to 0.5 mA.

Found in the schematic and not used: the PCF8563's interrupt (RTC_INTn) drives the 3.3 V rail's enable, so an RTC alarm could switch the board on from fully off. From off only the AI button wakes it, not UP, DOWN or touch, and a cold boot costs as much as a deep-sleep wake, so deep sleep is the better trade.

## Sleep design

- **Deep sleep between events**, with what the panel shows kept in RTC memory (a `ui::Screen` of a few dozen bytes). Each wake draws the previous frame again for the partial refresh. Light sleep was not needed: a deep-sleep wake is fast enough, and automatic light sleep would float the pins that hold the power latch and the panel's and touch's rails (ESP-IDF isolates every GPIO in light sleep unless told otherwise).
- **Time** comes from the PCF8563 at every wake: the chip's own RC clock, which times deep sleep, drifts by up to a few seconds a minute. The firmware wakes a second after the minute and, if the RC clock was fast, waits for it.
- **Clock schedule** ([schedule.cpp](../firmware/components/logic/schedule.cpp)): the clock shows and changes every minute on weekdays 06:30–09:00 and 14:00–20:00, and at weekends 07:00–20:00. Outside those hours the date takes its place, because a clock that isn't updated every minute would show a wrong time. Pressing a button shows the clock while the Sticky is awake.
- **Weather** every 30 minutes from 06:00 to 21:00 (Wi-Fi on for a few seconds, also setting the clock from SNTP), each followed by a grey full refresh, which also clears the ghosting of the minute updates.
- **Wake sources**: the timer, and any button. A button opens the menu; touch works while awake (60 s in the menu, 5 minutes in Tekenen, 20 s on Weer after the last input).
- **Touch in sleep**: off for now: the touch rail (GT911 in normal mode) costs too much to keep on unless the measurement above shows otherwise; then `kTouchWakes` in [main.cpp](../firmware/main/main.cpp) turns touch-to-wake on.
- **On USB** it stays awake, shows the clock all the time and responds at once.

## Budget

Estimated, per day; the hourly battery history replaces this with measurements.

| Item | How often | Charge |
|---|---|---|
| Clock minute: wake, draw, partial refresh (about 1.1 s at about 45 mA) | ~590 a day (8.5 h on weekdays, 13 h at weekends) | ~8 mAh |
| Weather: Wi-Fi, SNTP, HTTPS, grey refresh (about 5 s at about 80 mA) | 31 | ~4 mAh |
| Deep sleep floor (0.05–0.2 mA, datasheet estimate for the chip, gauge, RTC and regulators) | 24 h | 1–5 mAh |
| Using it: menu, Tekenen, a few drawings | a few times | ~5 mAh |
| **Total** | | **~18–22 mAh** |

That is about a month on a full charge (750 mAh, 90 % usable), twice the target. Keeping the touch rail on in sleep would add the GT911's current around the clock: at 2–3 mA, a typical figure for a scanning touch controller (not measured yet), that is 50–70 mAh a day and less than two weeks, which is why touch wakes only once the measurement says it is cheap.
