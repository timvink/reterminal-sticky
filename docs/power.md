# Power

The Sticky runs on a 750 mAh battery and should last two weeks per charge: about 50 mAh a day, or 2.2 mA on average. This page has what was measured on the device (a v1 board with an SSD1677 panel), the sleep design that follows from it, and the budget.

## How it was measured

The BQ27220 fuel gauge measures the battery current itself. Its stock profile assumes a 10 mΩ sense resistor, but the board has 100 mΩ (R46; Seeed's `demo_battery.cpp` says the same), so its mA and mAh registers read ten times too high. Divided by ten they give 0.1 mA resolution. On USB the charger feeds the system and charges the battery, so only runs on battery say anything about consumption, and there are no logs then: the CH343P runs from USB power.

So a spike firmware (`firmware/main/spike.cpp` in commit 8f54589, removed since) ran its tests on battery, a few minutes per configuration, kept the gauge's readings in NVS and printed them once USB was back. Each configuration is judged by the change of the coulomb counter (0.1 mAh steps, so 2.4 mA resolution over 2.5 minutes) and the gauge's current right after the wake (it reads 0.0 below about 0.5 mA). The app firmware writes the battery's charge to NVS once an hour; `make logs` after a day on battery prints the average current per hour, which is the real-world check of the budget below.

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
| Battery current, deep sleep, panel rail on (touch off) | 21.6 mA, whether the panel's controller was in its deep sleep or idle after a reset, and with or without the buttons as wake sources |
| Battery current, deep sleep, panel rail off, its lines low | below 0.5 mA: no step of the coulomb counter in 2.5 minutes, gauge 0.0 mA. The same with only the power latch held. |
| Battery current, awake and idle (no Wi-Fi), panel rail on | 31 mA, so the chip itself takes about 10 mA |
| Touch rail on, GT911 in normal mode | 3–5 mA more (5-minute runs on 27 Dec, panel rail on: 23–24 mA off, 27 mA on) |
| Touch rail on, GT911 in gesture mode | about 2 mA more |

The first measurement found 24 mA in deep sleep, a charge lasting about 30 hours. Splitting it up showed that the e-paper rail (EP_3V3, switched by GPIO47) draws about 21 mA whenever it is on, even with the controller asleep; nothing in the schematic explains that, but Seeed's own peripheral demo also switches the rail off for deep sleep. So the firmware powers the panel only for a refresh (see below), which costs 0.1 s of settling per refresh.

Found in the schematic and not used: the PCF8563's interrupt (RTC_INTn) drives the 3.3 V rail's enable, so an RTC alarm could switch the board on from fully off. From off only the AI button wakes it, not UP, DOWN or touch, and a cold boot costs as much as a deep-sleep wake, so deep sleep is the better trade.

## Sleep design

- **Panel power only during a refresh.** The rail is switched on, left 100 ms to settle (as in Seeed's drivers), the controller is reset and refreshed and put in its deep sleep, and the rail goes off again, with every line to the panel low so none feeds it through its protection diodes. A partial refresh still works this way (0.86 s including the settling), because the controller never needed anything from before.
- **Deep sleep between events**, with what the panel shows kept in RTC memory (a `ui::Screen` of a few dozen bytes). Each wake draws the previous frame again for the partial refresh. Light sleep was not needed: a deep-sleep wake is fast enough, and automatic light sleep would float the pins that hold the power latch and the panel's and touch's rails (ESP-IDF isolates every GPIO in light sleep unless told otherwise).
- **Time** comes from the PCF8563 at every wake: the chip's own RC clock, which times deep sleep, drifts by up to a few seconds a minute. The firmware aims a second after the minute; a wake more than a second early (a fast RC clock, several seconds over an hour) sleeps again for the rest, a smaller one waits.
- **Clock schedule** ([schedule.cpp](../firmware/components/logic/schedule.cpp)): every minute from 07:45 to 09:15 on all days; on the five-minute marks during the rest of its hours, weekdays 06:30–09:15 and 14:00–20:00, weekends 07:00–20:00. It wakes on the mark, so the time is exact when drawn. Outside those hours the date takes its place. Pressing a button shows the clock, every minute, while the Sticky is awake.
- **Weather** every hour on the hour from 06:00 to 20:00 (Wi-Fi on for about 2.5 s, also setting the clock from SNTP), each followed by a grey full refresh, which also clears the trace of the partial updates.
- **Per app**: only the active app is on the screen while it sleeps, so the timer follows that app ([schedule.cpp](../firmware/components/logic/schedule.cpp)). Weer: the clock and weather schedule above. Agenda: no clock; it wakes on the hour and the half hour from 06:00 to 20:30 to fetch the agenda (Wi-Fi as for the weather, a grey refresh only when it changed), and at midnight for the new day. Tekenen: nothing changes, so it sleeps for a day at a time. An app that isn't active fetches nothing; it fetches when it is opened.
- **Wake sources**: the timer, and any button. A button opens the menu; touch works while awake (60 s in the menu, then the active app; asleep 20 s after the last input on Weer, 60 s on the Agenda, 5 minutes in Tekenen).
- **Touch in sleep**: off. Touch-to-wake works, but the GT911 in normal mode adds 3–5 mA, 75–120 mAh a day, more than the whole budget. Gesture mode is cheaper but asserts INT on entry, so it can't wake the chip. Waking on touch needs INT idle when sleep starts (clear the GT911's status first), or the chip wakes at once; that code is in the spike.
- **On USB** it stays awake, shows the clock all the time and responds at once.

## Budget

Per day, from the measured times and currents where there are any; the hourly battery history replaces it with measurements. A clock wake is about 0.45 s of boot and drawing with the chip at about 30 mA (estimated; the panel's rail is off), then the partial refresh: 0.85 s (measured) at about 35 mA (21.6 mA for the rail and about 10 mA for the chip, measured, plus the panel's drive, estimated). A weather wake adds Wi-Fi (join 1.4 s, SNTP and HTTPS 0.8 s, measured) at about 100 mA (datasheet) and a 1.57 s grey refresh.

| Item | How often | Charge |
|---|---|---|
| Clock: wake, draw, partial refresh (about 44 mA·s) | ~180 a day: 90 per-minute (07:45–09:15), ~90 on the five-minute marks (weekdays ~89, weekends ~139), less those that fetch | ~2.2 mAh |
| Weather: Wi-Fi, SNTP, HTTPS, grey refresh (about 300 mA·s) | 15 | ~1.3 mAh |
| Deep sleep floor (measured below 0.5 mA; about 0.1 mA by the datasheets of the chip, gauge, charger, RTC and regulators) | 24 h | ~2.4 mAh (at most 12) |
| Using it: menu, Tekenen, a couple of drawings (about 1 mAh each: Wi-Fi on for the 15–20 s the service takes) | a few times | ~3 mAh |
| **Total** | | **~9 mAh (at most ~19)** |

With the **Agenda** as the active app instead: no clock wakes, 30 fetches a day (about 230 mA·s each without a grey refresh, more on the rare ones that change it) and one at midnight, about 2.1 mAh, so about 7.5 mAh a day in all. Tekenen as the active app costs little more than the floor.

That is about ten weeks on a full charge (750 mAh, 90 % usable), and still five weeks if the floor were as high as the gauge can't rule out: well above the two-week target. The old schedule (every minute for 8.5–13 hours a day, weather every 30 minutes) came to about 15 mAh a day. The floor is the uncertain part, so the hourly battery history after a day on battery is the check.
