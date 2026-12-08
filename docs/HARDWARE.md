# NX9 hardware notes

Found by reading the factory firmware of one unit and then testing.

## Screen

360x360 round, 8-bit parallel 8080 bus (`IF8080_PinGroup_1`), RGB565 high byte first. Controller probably GC9C01.

| Signal | Pin |
|---|---|
| D0..D3 | P3_5, P0_1, P0_2, P0_4 |
| D4..D7 | P4_0..P4_3 |
| WR / CS / DCX | P3_2 / P3_3 / P3_4 |
| Reset | P0_3 |
| Backlight (high = on) | P1_2 |
| Probably TE (input, unused) | P3_6 |

- The panel **ignores one-row windows**. Draw in blocks aligned to 2x2 (even start, odd end).
- After deep sleep the panel loses its setup: reset it and send the whole init sequence again.

## Buttons

P1_0 and P1_1 (the SWD pins), to ground when pressed, internal pull-up.

Using them as deep-sleep wake pins **does not work** on this unit: the wake signal fires on every sleep.
The firmware reads them each time the chip wakes to advertise instead.

## Battery

- P2_2 = ADC channel 2 in bypass mode. Battery mV = pin mV x 61 / 11.
- P3_1 is pulled to ground on the charger and floats otherwise.

## Vibration motor

P0_0, driven with PWM from timer 2 (`timer_pwm2`); low = off.

## Bluetooth quirks

- Realtek's `silent_ota` sample advertises as a **keyboard**. Android then makes up its own pairing code and asks you
  to type it on the device, so passkey pairing always fails. Advertise as a watch instead (3 places in `main.c`).
- While connected the chip still sleeps; the buttons are read from a 150 ms timer.

## Touch screen

CST816D (chip id `0xB6`, register `0xA7`) at I2C address `0x15`, on a bit-banged bus.

| Signal | Pin |
|---|---|
| SDA | P2_1 |
| SCL | P2_4 |
| Reset (low 10 ms, then wait 50 ms) | P2_0 |
| Interrupt (low while touched) | P3_0 |

- Registers `0x01`..`0x06`: gesture, finger count, X, Y. Coordinates match the screen.
- The chip's own **up and down gesture codes are swapped** on this panel (`0x01` = down, `0x02` = up).
  The firmware works out swipes from the coordinates instead.

## Not explored yet

The factory firmware also has drivers for an STK8321 accelerometer and an HX3605 heart rate sensor,
probably on I2C0 (P2_5 / P2_7). Not verified on hardware.
