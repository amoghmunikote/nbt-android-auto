# NBT Android Auto

[![License](https://img.shields.io/badge/license-PolyForm%20Noncommercial%20%2B%20GPL--3.0-blue)](NOTICE.md)

Wired Android Auto on the original BMW NBT, iDrive 4 (F-series, 2013–2016). Plug the phone into the car's USB port:
Android Auto starts by itself, with sound through the car's speakers and the iDrive controller to drive it.

> [!IMPORTANT]
> **This version compiles, but has not been tried in a car yet.** It joins two code bases that each ran in a car, but not
> together. Treat the first build as a test build.

[![Install](https://img.shields.io/badge/Install-2ea44f?style=for-the-badge&logo=githubactions&logoColor=white)](#install)

## Features

| | |
|---|---|
| **Phones** | Android phones on a USB data cable. Other phones only charge |
| **Picture** | Full screen, 1280×480, up to 60 fps |
| **Opening it** | <kbd>MENU</kbd> → **Multimedia** → **Android Auto** |
| **iDrive controller** | Controls the phone. <kbd>MENU</kbd> goes back to iDrive |
| **Buttons** | With a phone connected, <kbd>MEDIA</kbd> opens the media app playing, <kbd>NAV</kbd> the navigation app and <kbd>TEL</kbd> the phone app. <kbd>RADIO</kbd> opens the media app while Android Auto is on screen; elsewhere it is the radio. <kbd>BACK</kbd> goes to the phone, <kbd>OPTION</kbd> opens the option panel with **Settings** |
| **Steering wheel** | Skip and pause tracks |
| **Car's GPS** | Android Auto's navigation gets the car's position, direction and speed. Off: a file `car-gps-off` in the package folder, then restart the head unit. Not tried in a car |
| **Instrument cluster and head-up display** | The phone's navigation in a 6WA or 6WB cluster: arrow and distance, on the 6WB also street and lanes. For a 6WA with a head-up display, a file `hud-classic` in the package's folder draws into the head-up display instead |
| **Voice assistant** | With Android Auto on screen, press the steering wheel's voice button for Google Assistant; elsewhere it is BMW's voice control |
| **Volume** | A compact bar at the top of the picture with the level in percent. **Show volume changes in Android Auto** in **Settings** turns it off. Not tried in a car |
| **Mute** | The radio's on / off button also pauses the phone; pressing it again plays on. Only the music is muted: navigation and the Assistant still speak. Starting the music takes the mute off, at the volume from before. Not tried in a car |
| **Sound** | Music and navigation through the car's speakers. Android Auto music reaches the amplifier unchanged (44.1 kHz, bit for bit at 0 dB gain); everything else goes through a high-quality resampler |
| **Calls** | Over the car's own Bluetooth telephone, as without Android Auto. The phone pairs and connects by itself once it is plugged in ([below](#usb-and-bluetooth)). A call pauses the music, which plays on afterwards. Android Auto stays on screen when a call comes, is answered and ends (not tried in a car) |
| **Night mode** | Dark maps with the headlights on |
| **Size of the interface** | **Settings** → **Advanced** → **Android Auto DPI**, 100 to 200. A change reconnects the phone |
| **Parking sensors** | Steps aside for the parking view and the reversing camera, and comes back once the camera is closed. The return is not tried in a car |
| **Reconnecting** | Comes back by itself when the phone is plugged in again or the car restarts |

## USB and Bluetooth

**USB** carries Android Auto: the picture, music, navigation prompts and Google Assistant with the car's microphone.

**Bluetooth** is only for phone calls, and only the car's own telephone function. Plugging the phone in sets it up:

- **Paired, but not connected:** the phone switches its Bluetooth on and connects. If it has not after 15 seconds, the car
  connects it.
- **Not paired:** the car goes into pairing mode, and the phone and the car pair with each other. The car confirms only the
  phone on the USB cable, compares the six-digit code over USB, and leaves pairing mode when the phone is connected, when it
  is unplugged, or after 90 seconds. The phone may ask you to allow it the first time.
- **Another phone is already the car's telephone:** the car does not disconnect it.

This is **not tried in a car**. The messages to the car are the ones iDrive's own Bluetooth menu sends, read from the head
unit's software; how the car's Bluetooth module answers them can only be seen in the car. If it does not work, pair the phone
in iDrive as usual. Right after the first installation the software has to learn the car's Bluetooth address: if the phone was
plugged in before that, plug it in again. An empty file `bt-pair-off` in the package's folder
(`/var/opt/hmi/data/rw/NbtWiredAutoRT`) turns all of this off. Without pairing, Android Auto still works, but calls do not use
the car's speakers and microphone.

Android Auto over Wi-Fi is not part of this project.

## Install

> [!CAUTION]
> Only for the original NBT (iDrive 4). **Not** for CIC (iDrive 3), NBT Evo (iDrive 5 and 6), EntryNav or later
> iDrive generations.
>
> **Check which unit you have:** <kbd>MENU</kbd> → Navigation → press <kbd>OPTION</kbd> → scroll to the bottom → **Navigation system
> version**. The map name has to contain **NEXT**, for example `Road Map EUROPE EAST NEXT 2025` (region and year don't
> matter). In coding tools the unit should show up as **HU_NBT**.

> [!WARNING]
> Experimental software that modifies the vehicle's head unit. Installation or use may cause an inoperable head unit,
> unexpected restarts, or loss of other functionality. You use it at your own risk.
>
> **Never run `/sbin/shutdown` on the head unit:** it locks the unit at boot until the car's battery is disconnected.

### Requirements (before you start)

- [ ] **BMW with the original NBT**: a map name with **NEXT** and **HU_NBT** in coding tools (see the caution box above). CIC,
  NBT Evo and EntryNav are not supported.
- [ ] **REMOTE_HMI and TERMINAL_UI turned on in the HU_NBT coding.** The Android Auto page runs as a TerminalUI
  page inside iDrive's remote HMI, so without these two iDrive won't load it and nothing shows up. You can code them
  with E-Sys or any other coding tool.
- [ ] **A Windows laptop.** Other systems can use the Python version of the installer.
- [ ] **An ENET cable** from the laptop to the OBD port, with the ignition on.
  - The NBT is normally at `169.254.199.99`.
  - Sometimes it isn't there, for example after the head unit restarted and the gateway didn't answer. In that case
    the NBT picks another `169.254.x.x` address for itself.
  - SSH normally answers on port `22`. If you unlocked it with a USB file made by HU Tool, it's on port `31`
    instead: the installer tries `31` by itself when nothing answers on `22`.
  - **The installer makes SSH permanent.** It reads the head unit's `SYS_DEBUG` setting and, when it is off, stores
    `0x01`, so SSH stays on port `22` without the USB stick (after the car has slept). Uninstalling leaves it on. Dealer
    diagnostics may show an "unauthorised access" fault.
- [ ] **SSH root access to the NBT.** The stock unit doesn't allow it, so you need to unlock it once, for example with
  FeatureInstaller and a feature code (FC), or through the debug serial port
  ([upstream's guide](https://github.com/valinet/nbt-aacp/blob/main/docs/SSH-ACCESS-SERIAL.md)).
- [ ] **An Android phone and a USB data cable** (not a charge-only one).
- [ ] **No other phone package on the head unit.** The installer stops if it finds one: remove it with its own installer
  and restart the head unit first.

### Steps

1. **Build the installer** from this repository ([how](installer/README.md#building)).
2. **Connect the laptop** with the ENET cable and turn the ignition on.
   - Make sure the car's battery is well charged first; if it's low, don't start. The install usually takes a few
     minutes. A battery charger or power supply isn't required, but use one if you have it.
3. **Run the installer** and fill in the window:
   - **NBT IP address**: `169.254.199.99` is already there. Change it only if your NBT answers at another address.
   - **Port**: `22`, or `31` if you unlocked SSH with HU Tool.
   - **User**: `root`. Leave it.
   - **Password**: the NBT's root password.
   - **Slot**: leave it on *the one not running (default)*.
4. **Click Install / Update** and wait. Every file shows up as `write` (copied) or `same` (already there). It's done
   when the last line says **Done. Now restart iDrive …**
   - If it stops with an error while copying (`Read-back mismatch`, `Command failed`, `Timeout`), click
     **Install / Update** again. It carries on where it stopped.
   - Any other error: the message says what is wrong. **Save diagnostic logs** collects the details.
5. **Restart the head unit** with **Reboot head unit** in the installer. Holding the power button for 30–60 seconds
   also works, but not on every unit.
   - A new version is **not** checked for stability. If it makes iDrive crash at start, it is loaded again every
     time: keep a USB stick with a file `disable_androidauto.txt` at hand, which switches this project off.
6. **Plug the phone into the car's USB port**, unlock it and accept Android Auto's questions. The Android Auto screen
   shows on two lines what it's doing. If it isn't there, open it from <kbd>MENU</kbd> → **Multimedia** → **Android Auto**.
   - If it says to reconnect the phone, unplug it for more than 10 seconds.
7. **For calls**, the phone and the car's Bluetooth pair by themselves. If they don't, pair them in iDrive.

**Updating:** build the new version and run its installer the same way. Your settings stay.

**Removing:** click **Uninstall**, then restart the head unit.

## Logs

Click **Save diagnostic logs** in the installer: it downloads them as a zip. `native.log` is the supervisor,
`switch.log` the switch to Android Auto, `capture-N.log` one session, `nbt_decoder-N.log` the picture.

## Credits and licences

The Android Auto session, its sound and microphone come from [valinet/nbt-aacp](https://github.com/valinet/nbt-aacp)
(29b9e5f), which builds on [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto) by nanaisu. Parts are GPLv3 and
parts PolyForm Noncommercial, so **commercial use is not allowed**: see [NOTICE.md](NOTICE.md).
