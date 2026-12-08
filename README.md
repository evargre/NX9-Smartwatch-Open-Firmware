# NX9-Smartwatch-Open-Firmware

Open firmware for the **NX9** round smartwatch (Realtek **RTL8762D**, 360x360), installed over Bluetooth from Linux.
No soldering, no debugger, no FitCloudPro. [Léelo en español](README.es.md).

![Watch face, off and on the charger](docs/preview.png)

*Rendered on a PC from the watch face code, not a photo.*

## Read this first

- **You can permanently brick your watch.** There is one firmware bank and no recovery without hardware access.
- **The original firmware is erased.** There is no way back, and heart rate, steps and notifications are gone.
- **Tested on a single unit.** Watches that look identical can use other chips or pins. The installer only
  accepts the factory versions it was written for (patch `0.0.240.5`, app `1.0.0.18`). Do not bypass that check.
- **Limited security.** Only a paired phone can use the phone channel, but updates and PC commands stay open on
  purpose (they are the only way to recover the watch): any device in range can read the flash or install firmware.
- These files were reorganised for publication. They build, and the extracted data matches the tested
  firmware, but this exact set has not been installed on a watch.

## What works

- Two dot-matrix watch faces (swipe up or down); the watch remembers your choice
- Touch screen: swipe left and right between face, stopwatch and countdown timer
- Battery gauge and Bluetooth state icon
- Charging indicator (not yet confirmed on hardware)
- Both buttons turn the screen on and off; it also turns off after 20 s
- Deep sleep, also while the phone is connected (battery life not measured yet)
- Vibration
- Incoming calls from an Android phone: caller on screen, mute or reject
- Pairing with a 6 digit code shown on the watch
- Further updates over Bluetooth

Not done: heart rate, steps, message notifications. The screen text is in Spanish.

![Watch faces](docs/faces.png)

![Stopwatch, timer and alarm](docs/screens.png)

| Screen | Tap | Hold | Swipe up / down |
|---|---|---|---|
| Watch face | | | change face |
| Stopwatch | start / pause | reset | |
| Timer | digits: start / pause; − and +: one minute | reset | five minutes |

![Incoming call screens](docs/calls.png)

## Build

You need `git`, `make`, `arm-none-eabi-gcc` with newlib, and Python 3.

```sh
./preparar.sh          # fetches Realtek's SDK, applies our changes, builds
python3 -m venv venv && venv/bin/pip install -r requirements.txt
```

The updates are AES encrypted with Realtek's default OTA key, which is not included here. Put its 64 hex
digits in `tools/clave_ota.txt`. It appears as `KEY` in `ota_flash.py` of
[bsw051-open-firmware](https://github.com/once-human/bsw051-open-firmware).

## Install

Find your watch's address (`bluetoothctl scan le`), keep the watch **charging**, and run, in this order:

```sh
export NX9_MAC=XX:XX:XX:XX:XX:XX
venv/bin/python tools/instalar.py                    # dry run, no Bluetooth
venv/bin/python tools/instalar.py --comprobar        # reads versions only; stop if it warns
venv/bin/python tools/vincular.py                    # pairs, asks permission to update
venv/bin/python tools/instalar.py --instalar patch   # erases the original firmware from here on
venv/bin/python tools/instalar.py --instalar stack
venv/bin/python tools/instalar.py --instalar app     # the screen stays dark for now
```

### Screen data (needed once)

The screen's start-up sequence comes from the factory firmware and has no licence to be shared, so it is **not in
this repository**. The factory code is still in your watch's flash after the install; copy it and build again:

```sh
venv/bin/python tools/copiar_memoria.py              # copies 1 MB over Bluetooth to tools/memoria.bin
venv/bin/python tools/extraer.py tools/memoria.bin   # writes firmware/local/ (never publish it)
./preparar.sh
venv/bin/python tools/instalar.py --instalar app
venv/bin/python tools/reloj.py                       # sets the time and starts the watch face
```

This also extracts the factory battery curves. Without them the gauge uses a rough linear estimate.

After a reboot or an empty battery the screen stays off until the paired phone reconnects (or you run `tools/reloj.py`).

## Phone calls (Android)

The watch talks to [Gadgetbridge](https://f-droid.org/packages/nodomain.freeyourgadget.gadgetbridge/) as if it were a Bangle.js.

1. Start the watch face once with `tools/reloj.py`.
2. Hold **both buttons for 3 s** until the watch shows `EMPAREJAR` (pair). It waits 2 minutes.
3. In Android's Bluetooth settings, pair `NX9-OPEN` and type the code shown on the watch.
4. In Gadgetbridge enable *Discover unsupported devices*, long-press the watch, *Add test device*, type *Bangle.js*.
   Grant it the phone, contacts, call log and notification permissions.

When a call comes in, the top button mutes and the bottom button rejects. While the phone is connected the
PC cannot connect: disconnect it before updating.

![Pairing screens](docs/pairing.png)

## Changing it

Rebuild with `./preparar.sh` (it resets the files inside `sdk/`, so edit `firmware/`), then
`instalar.py --instalar app`. Keep these in every version, or you may lose the watch:

- the Bluetooth update service, and the watchdog
- little new code at boot: screen and clock only start on request (a PC command or the paired phone)

## Layout

| Path | Contents |
|---|---|
| `firmware/src/` | screen, touch, watch faces, stopwatch, timer, sleep, battery, vibration and phone code |
| `firmware/aplicar_cambios.py` | applies our changes to Realtek's SDK |
| `tools/` | installer and PC scripts |
| `docs/HARDWARE.md` | pins and hardware quirks |

## Credits

- [Realtek RTL8762D SDK](https://gitee.com/realmcu/rtl8762d-hmi-sdk): base application, drivers, update service
- [bsw051-open-firmware](https://github.com/once-human/bsw051-open-firmware) by byonkar: showed it could be done; reference for the installer
- [FitCloudPro Android SDK](https://github.com/htangsmart/FitCloudPro-SDK-Android): reference for pairing with the factory firmware

## Licence

[MIT](LICENSE) for the code written for this project. It does not cover what you download or extract yourself:

| Not included | Why | How to get it |
|---|---|---|
| Realtek SDK and its images | Realtek's copyright and terms | `preparar.sh` downloads it from Realtek's repository |
| Screen sequence, battery curves | part of the factory firmware | `tools/extraer.py`, from your own watch |
| OTA key | Realtek's | see *Build* |

A firmware image you build contains Realtek code, and the screen data once extracted. Check their terms before sharing it.
