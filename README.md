<div align="center">

<img src="assets/icon.png" alt="" width="112">

# NBT Android Auto

**Wired Android Auto on the original BMW NBT head unit (iDrive 4).**

Plug your phone into the car's USB port and Android Auto starts by itself: full screen, sound through the car's
speakers, driven by the iDrive controller, with navigation in your instrument cluster.

[![License](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)
[![Head unit](https://img.shields.io/badge/head%20unit-NBT%20(iDrive%204)-1c69d4)](#compatibility)
[![Connection](https://img.shields.io/badge/connection-USB-3ddc84)](#usb-and-bluetooth)

[Features](#features) · [Compatibility](#compatibility) · [Install](#install) · [Using it](#using-it) ·
[Settings](#settings) · [Troubleshooting](#troubleshooting) · [Building](#building) · [How it works](#how-it-works)

</div>

> [!WARNING]
> This is unofficial software that modifies your vehicle's head unit. It can leave the head unit inoperable, cause
> unexpected restarts or remove other functions. You use it at your own risk. It is not affiliated with or endorsed by
> BMW or Google.
>
> **Never run `/sbin/shutdown` on the head unit.** It locks the unit at boot until the car's battery is disconnected.

## Features

### Android Auto

- **Full screen**, 1280×480, up to 60 fps, with dark maps when the headlights are on.
- **Starts by itself** when the phone is plugged in, and comes back after a replug or a car restart.
- **Google Assistant** on the steering wheel's voice button, using the car's microphone.
- **The car's GPS**: navigation gets the car's position, heading and speed.
- **Adjustable interface size**, from 100 to 200 DPI.

### Sound

- Music, navigation speech and the Assistant through the car's speakers.
- Music reaches the amplifier unchanged (44.1 kHz, bit for bit at 0 dB gain); other streams go through a high-quality
  resampler.
- **The radio's mute button mutes only the music**, and pauses the phone. Google Assistant and navigation stay
  audible: the mute is lifted while they speak and put back afterwards. Press play while muted and the volume returns
  to where it was.
- A compact volume bar in the middle of the picture.

### Phone calls

- Calls use the car's own Bluetooth hands-free, and Android Auto **stays on screen** while a call rings, is answered
  and ends.
- The phone **pairs and connects by itself** once it is plugged in ([details](#usb-and-bluetooth)).

### In the car

- **Turn-by-turn directions in a 6WA or 6WB instrument cluster**: arrows, roundabout exits and distance; a 6WB also
  shows the street and lanes.
- Steps aside for the **parking sensors and reversing camera**, then returns to Android Auto if that is where you were.

### Installer

- One window: IP address, root password, **Install**.
- **Two slots (A/B)**: an update never overwrites the version you are running.
- Every file is read back and compared before it is used.
- **Makes SSH permanent**, so an unlock from a USB stick has to be done only once.

## Compatibility

| | |
|---|---|
| **Head unit** | Original BMW NBT, iDrive 4 (`HU_NBT`), F-series, about 2013–2016 |
| **Not supported** | CIC (iDrive 3), NBT Evo (iDrive 5 and 6), EntryNav and later generations |
| **Phone** | Android with Android Auto, on a USB **data** cable |
| **Tested on** | BMW F15 with a 6WA cluster, no head-up display. The 6WB cluster and head-up display drawing have not been tested on this car |

**Check your unit:** <kbd>MENU</kbd> → **Navigation** → <kbd>OPTION</kbd> → scroll to the bottom → **Navigation system
version**. The map name has to contain **NEXT** (for example `Road Map EUROPE EAST NEXT 2025`; region and year do not
matter). In coding tools the unit shows as **HU_NBT**.

## Install

### Before you start

- [ ] A car that matches [Compatibility](#compatibility).
- [ ] **`REMOTE_HMI` and `TERMINAL_UI` enabled** in the `HU_NBT` coding (E-Sys or any coding tool). Android Auto's page
  runs inside iDrive's remote HMI; without these two, nothing appears.
- [ ] **SSH root access** to the head unit. The stock unit refuses it, so unlock it once, by any of:
  - a USB stick made with **HU Tool** (NBT-SSH). Its SSH answers on port `31`;
  - **FeatureInstaller** with a feature code;
  - the **debug serial port**
    ([guide](https://github.com/valinet/nbt-aacp/blob/main/docs/SSH-ACCESS-SERIAL.md)).
- [ ] A Windows laptop (a Mac or the plain Python script also work) and an **ENET cable** to the OBD port.
- [ ] A well-charged car battery, or a charger.
- [ ] **No other phone package** on the head unit. The installer stops if it finds one: remove it with its own
  installer and restart the head unit first.

### Steps

1. **Download the installer** from this repository's **Releases** page, or [build it yourself](#building).
2. **Connect** the laptop with the ENET cable and turn the ignition on.
3. **Run** `NBT-Android-Auto-Installer.exe` and fill in:

   | Field | Value |
   |---|---|
   | NBT IP address | `169.254.199.99` (the usual address) |
   | Port | `22`. If nothing answers there, the installer tries `31` |
   | User | `root` |
   | Password | your head unit's root password |
   | Slot | leave on *the one not running* |

4. Click **Install / Update** and wait for **Done. Now restart iDrive**.
5. Click **Reboot head unit**.
6. **Plug in the phone**, unlock it and accept Android Auto's prompts.

**Update:** run the new version's installer the same way. Settings are kept.
**Remove:** click **Uninstall**, then restart the head unit.

More about slots, what is written to the head unit and the command line: [installer/README.md](installer/README.md).

### Permanent SSH

During an install the installer reads the head unit's `SYS_DEBUG` setting. If it is off, it sets `0x01`, reads it back
and stores it. SSH then answers on port `22` without the USB stick, once the car has been locked and asleep for about
15 minutes. Uninstalling leaves this on. Dealer diagnostics may report an "unauthorised access" fault.

## Using it

Android Auto opens by itself. You can also find it under <kbd>MENU</kbd> → **Multimedia** → **Android Auto**.

| Control | With a phone connected |
|---|---|
| **iDrive controller** | Operates Android Auto |
| <kbd>MENU</kbd> | Back to iDrive |
| <kbd>BACK</kbd> | Back within Android Auto |
| <kbd>OPTION</kbd> | Option panel with **Settings** |
| <kbd>MEDIA</kbd> | The media app that is playing |
| <kbd>NAV</kbd> | The navigation app |
| <kbd>TEL</kbd> | The phone app |
| <kbd>RADIO</kbd> | On the Android Auto screen: the media app. Elsewhere: the radio |
| **Steering wheel** | Skip and pause |
| **Voice button** | On the Android Auto screen: Google Assistant. Elsewhere: BMW voice control |
| **Mute button** | Mutes the music only |

## Settings

On the Android Auto screen press <kbd>OPTION</kbd> → **Settings**. Options marked **\*** apply after a reboot.

| Setting | What it does |
|---|---|
| Connect automatically when a device is plugged in | Off: the phone waits until you open the Android Auto page |
| Listen to Android Auto | Makes Android Auto the car's audio source |
| Resume playback when coming back | Continues the music when you return to Android Auto |

**Settings → Advanced**

| Setting | What it does |
|---|---|
| Open when connected | Never, at startup, or always |
| Resume playback when connected | Starts the music with each new connection |
| Voice button starts the Assistant | Off: the button stays BMW voice control |
| Audio gain | −24 to +24 dB |
| Android Auto DPI | Size of the interface, 100 to 200 |
| Show volume changes in Android Auto | The volume bar |
| Driver side | Automatic, left or right |
| Color scheme | Automatic, day or night |
| Always mute audio when announcing navigation | Silences the music during prompts instead of lowering it |
| Use entire display width \* | Full width or the split-screen size |
| Decode picture from device in software \* | Fallback if hardware decoding misbehaves |
| Limit display rate to 30 FPS \* | Asks the phone for 30 fps |
| Show frame rate overlay | Frames per second on screen |
| Logging | Keeps logs across restarts |
| Restore audio source when disconnected | Returns to what played before |
| Hide Android Auto picture (debug) | For development |
| Reset values / Reboot | Restore defaults, or restart the head unit |

**Settings → About** shows the version in each slot and switches between them.

A few options are plain files in `/var/opt/hmi/data/rw/NbtWiredAutoRT/` (create them over SSH):

| File | Effect |
|---|---|
| `car-gps-off` | Android Auto uses the phone's GPS instead of the car's (restart the head unit) |
| `bt-pair-off` | No automatic Bluetooth pairing or connecting |
| `hud-classic` | For a 6WA with a head-up display: draw directions there instead of in the cluster |

## USB and Bluetooth

**USB** carries Android Auto itself: picture, music, navigation, the Assistant and the car's microphone.
**Bluetooth** is used only for phone calls, through the car's own telephone function. Plugging in the phone sets it up:

- **Paired but not connected:** the phone turns its Bluetooth on and connects; after 15 seconds the car connects it.
- **Not paired:** the car enters pairing mode and the two pair. The car confirms only the phone on the USB cable,
  comparing the six-digit code over USB, and leaves pairing mode once connected, unplugged, or after 90 seconds.
- **Another phone is already the car's telephone:** it is left connected.

On the very first install the software has to learn the car's Bluetooth address, so replug a phone that was already
plugged in. If pairing does not happen, pair the phone in iDrive as usual. Without Bluetooth, Android Auto still
works; calls just do not use the car's speakers and microphone.

Wireless Android Auto (over Wi-Fi) is not part of this project.

## Troubleshooting

| Problem | Try |
|---|---|
| No Android Auto entry under Multimedia | Check the `REMOTE_HMI` and `TERMINAL_UI` coding, then restart the head unit |
| The phone only charges | Use a data cable, unlock the phone, check that Android Auto is enabled on it |
| "Reconnect the phone" | Unplug it for more than 10 seconds |
| Installer cannot connect | Check the cable and ignition. After a restart the head unit sometimes takes another `169.254.x.x` address |
| Install stops with `Read-back mismatch`, `Command failed` or `Timeout` | Click **Install / Update** again; it carries on |
| "SSH could not be made permanent" | Android Auto is still installed. Keep your USB stick and send the `syset>` lines from the log with a report |
| iDrive crashes at start | Switch slots in **About**, or use the USB switch below |

**USB off switch:** a FAT32 stick with a file `disable_androidauto.txt` at its root, plugged in before iDrive starts,
keeps this project from loading. This has not been tried in a car.

**Logs:** click **Save diagnostic logs** in the installer *before* restarting the head unit (most logs are kept in
memory). In the zip, `knob.log` covers buttons, audio and Bluetooth, `capture-N.log` a session, `nbt_decoder-N.log` the
picture and `native.log` the supervisor.

## Building

You need:

- the **QNX SDP 6.5.0** toolchain with its licence (in `C:\QNX650` or `local\QNX650\`);
- `libAppFramework.A.so` and `libCoreFramework.A.so` from `/opt/hmi/lib` of your own head unit, in `local\hmi-libs\`;
- `cert.pem`, `key.pem` and `ca.pem` in `local\pem\`: the certificate the head unit presents to the phone;
- Python 3.8 or later.

```powershell
python scripts/build_all.py
python -m venv build\installer-venv
build\installer-venv\Scripts\python -m pip install pyinstaller "paramiko>=3.4,<4"
installer\build_windows.ps1
```

The result is `installer\dist\NBT-Android-Auto-Installer.exe`. Everything in `local\` is yours and is never committed.
Details and the macOS build: [installer/README.md](installer/README.md#building).

## How it works

```
phone ──USB──▶ nbt_androidauto ──H.264──▶ nbt_decoder ──▶ iDrive screen
                  │    ▲
                  │    └── car microphone, GPS
                  ├── audio ──────────────▶ amplifier
                  └── navigation ─▶ nbt_cluster ──▶ instrument cluster

iDrive controller, steering wheel, mute, calls ◀─▶ nbt_knob (car's MOST bus)
Android Auto page and settings ◀─▶ iDrive HMI plugin
```

A supervisor, `native_service`, runs one session after another. A small loader starts the plugin from the active slot.
The full source map is in [src/README.md](src/README.md).

## Contributing

Bug reports are most useful with the car model, the head unit's map version, the phone model and the diagnostic logs.
Logs can contain street names and device names, so look through them before posting them publicly. Read
[AGENTS.md](AGENTS.md) before running anything on a head unit.

## Credits and licences

The Android Auto session, sound and microphone come from [valinet/nbt-aacp](https://github.com/valinet/nbt-aacp)
(29b9e5f), which builds on [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto) by nanaisu.

This project is free software under the **GNU General Public License v3.0** ([LICENSE](LICENSE)). Code from
NBT-AAD is included under the GPL by permission. See [NOTICE.md](NOTICE.md) for authors and third-party parts.

Android Auto is a trademark of Google LLC. BMW and iDrive are trademarks of BMW AG.
