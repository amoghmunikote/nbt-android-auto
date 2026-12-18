# NBT Android Auto

Wired **Android Auto** for the **original BMW NBT head unit** (CIC successor, 2013–2016, QNX 6.5 on x86), with no extra
hardware. The phone's picture fills the display with every pixel, you control it with the iDrive controller, the
music shows with title and cover like a built-in source, and turn-by-turn guidance shows up in the instrument cluster.

> **Status: community prototype, Android Auto only.** It works in the developer's car (BMW F07, 2014, OnePlus 7 Pro).
> It has not been tested on other cars, other NBT software levels (I-Stufen) or NBT Evo. **Apple CarPlay was removed
> on 2026-11-29** on the former branch `tier1-from-valinet`, now merged into `main`; it is still in the git history and in releases up to
> 2026.11.28. Several features below are **built with the QNX compiler only and not yet driven in a car**; they are
> marked. Read the [disclaimer](#disclaimer) first.

**Thanks to Valentin Radu ([valinet](https://github.com/valinet/nbt-android-auto)):** the sharp picture, hardware
decoding and the head unit reset are his work, see [Credits](#credits).

🎬 **Sneak peek:** [see it running in the car (Instagram video)](https://www.instagram.com/reel/DfkW1wYsB__/)

🇩🇪 **Deutsch:** Kurzfassung [weiter unten](#deutsch), Installationsanleitung in [installer/README.md](installer/README.md).

## Features

- **Android Auto over USB**: any Android phone, no phone-specific configuration.
- **Sharp picture**: 1280x480, every display pixel is a phone pixel, decoded by the **car's own H.264 decoder**
  (hardware decoding is always on; `nbt_decoder` falls back to the CPU by itself if the car refuses it). The phone is
  asked for **60 pictures a second** by default; the file `decoder.30fps` in the package goes back to 30. There is no
  automatic drop to 30: when the decoder falls behind it drops pictures. Details: [DECODER.md](https://github.com/amoghmunikote/car-docs/blob/main/nbt-android-auto/DECODER.md).
- **iDrive controller**: turn = rotate, tilt = D-pad, press = OK, BACK = back. MENU / MEDIA / NAV / COM / OPTION are
  handled by the car itself and leave the phone's picture, which keeps running in the background.
- **BMW exit icon to the iDrive main menu** (new, not car-tested): the "exit to car" icon on Android Auto's home screen
  makes `nbt_knob` press MENU in the HMI, so the car's main menu opens instead of Android Auto restarting. The message
  itself was tested by hand on the car; the icon-to-MENU chain was not.
- **Menu entry** *Multimedia → Android Auto*: shows the status, starts the service 15 s after the HMI boots and brings
  a running session to the front.
- **Sound with title and cover**: the phone's music appears under Multimedia like a built-in source, with title,
  artist, album, cover and progress, also in the instrument cluster; skip works from iDrive and the radio panel keys.
  The phone has to be connected by Bluetooth as well (see [Sound](#sound)). The steering-wheel roller does **not** skip
  tracks any more (set `NBT_WHEEL_UP=88` / `NBT_WHEEL_DOWN=87` to bring that back; push = play / pause).
- **Navigation in the instrument cluster** (6WB cluster) while Google Maps guides a route: arrow, distance bar, street
  name, motorway/road shields and lanes (lanes not yet confirmed with a real phone). BMW navigation takes priority when
  it guides itself.
- **Night mode** (new, not car-tested): maps go dark when the headlights are on (the NBT has no day/night data, so the
  headlights stand in).
- **Parking assistant** (new, not car-tested): the picture steps aside while the park distance control is on screen and
  comes back when it closes (`nbt_knob` sends MENU to iDrive as the controller would).
- **Hold BACK to show** (new, not car-tested): holding BACK for 700 ms brings a running session to the front from any
  screen. Off with the file `hold-back-off` in `/var/opt/hmi/data/rw/NbtAndroidAutoRT`.
- **Assistant and car microphone** (new, not car-tested): Google Assistant hears the car's microphone. **Hold the
  steering-wheel voice button for 3 seconds** to start the Assistant, hold it 3 seconds again to dismiss it (the
  dismiss key is not verified); a short press stays with BMW's voice control. The stock voice session still starts at
  750 ms and cannot be suppressed from here. `NBT_MIC=0` / `NBT_PTT_ASSISTANT=0` turn these off.
- **Restart buttons** on the page: **Restart Android Auto** restarts only the service and saves a diagnostic snapshot
  first; **Restart NBT** restarts the whole head unit after a confirmation (see the limitations about the gateway).
- **Flag files instead of a settings page** (the iDrive settings page and the Decoder button were removed on
  2026-11-29): create or delete empty files in `/var/opt/hmi/data/rw/NbtAndroidAutoRT/` over SSH. They apply at the next
  start of the service: `decoder.30fps`, `decoder.showfps`, `decoder.novolume`, `hold-back-off`,
  `usb-sound`, `usb-sound.f6`, `com-call`, `bt-audio`.

## Sound

The phone's sound does not need an AUX cable or the phone's own Bluetooth music entry. It plays through an Apple
entry that this project adds under Multimedia, so iDrive shows what is playing and the skip keys work:

**Plug the phone in by USB and connect it by Bluetooth.** Since 2026.11.26 the order does not matter:
Bluetooth may already be connected when the cable is plugged in, the session's sound then comes by itself, and after
unplugging the phone's own Bluetooth music plays again.

Navigation prompts of Android Auto still come from the phone over its normal Bluetooth connection.

**Sound over USB without Bluetooth (new, not car-tested):** the package files `usb-sound` (connection `b8`, the
browser source, interrupts the radio) or `usb-sound.f6` (connection `f6`, a main source) send Android Auto's music,
navigation voice and system sounds into the car's amplifier over USB. No title, cover or skip keys in iDrive in this
mode. Calls stay on Bluetooth. Whether `f6` works on an F07 is not known.

**Audio source log (new):** `nbt_knob` now logs the car's audio source table (`[Source]` lines in `knob.log`: the id of
each source, calls as connection 090/093). Nothing is switched. It prepares prompts over the radio and pausing music
during calls; to finish it, select the project's Apple entry under Multimedia in the car and note its id from the log.

## Known limitations

- **Sound needs Bluetooth** for title, cover and skip: see [Sound](#sound). Tested with one Android phone.
- **iPhones / CarPlay are not supported** any more (removed 2026-11-29).
- **Restart NBT may say "Gateway not reachable":** the button runs `nbt_reset` on the head unit, which could not connect
  to the gateway's diagnostic port on the developer's car (the head unit seems to have no route to it; from a laptop on
  the ENET cable the same request works). A reset sent from the laptop through the gateway (HSFZ, UDS `11 01`) restarts
  the unit. Not fixed yet. **Never run `shutdown` on the head unit.**
- **Nothing from the 2026-11-29 changes is car-tested:** the CarPlay removal, the menu changes (settings page and
  Decoder button removed), always-on hardware decoding, 60 fps by default, the exit icon to MENU and the voice hold.
  Build and try them one at a time.
- **The HMI handles the hard keys itself:** MEDIA, NAV, COM, MAP and OPTION leave the projection and open the stock
  screens; `nbt_knob` only observes and cannot stop that. A mapping of these keys to phone apps was tried and removed.
- **New picture path, one car:** if the picture stays away on your car, the stock player path of earlier versions
  (800x480) is still in the package: create the file `decoder.off` in `/var/opt/hmi/data/rw/NbtAndroidAutoRT` and
  restart the head unit. Please report it.
- **Restart NBT** needs the address of the car's gateway. The installer has a Gateway field with a Search button and looks it up itself if the field is empty; without an address the page says
  "Gateway not reachable" ([src/idrive/reboot/README.md](src/idrive/reboot/README.md)).
- No map picture in the instrument cluster: the 6WB cluster shows pictures only in its top line (turn arrow, shields).
- Switch iDrive split screen off (OPTION → split screen off): the picture uses the whole display.
- **Wired only.** Wireless Android Auto is not built in. One user reports that an aftermarket wireless Android Auto
  adapter on the car's USB port works in an F11, with occasional disconnects
  ([#3](https://github.com/JayJay3071/nbt-android-auto/issues/3)); I have not tested this myself.
- Tested with one car and one Android phone only.

What changed between versions: [CHANGELOG.md](CHANGELOG.md).

## Requirements

- BMW with the **original NBT** (not NBT Evo, not CIC). NBT Evo uses a different DSI library and is not supported.
- **SSH root access to the NBT** and its root password. The installer does not set this up for you, see
  [Getting SSH access](#getting-ssh-access).
- A laptop connected to the car with an **ENET cable** (the NBT usually answers at `169.254.199.99`).
- A USB cable for the phone.

## Getting SSH access

The stock NBT does not accept SSH logins, so SSH has to be unlocked (patched) once before you can install anything.

- **How it was done on the developer's car:** with **FeatureInstaller**. It can take **several attempts**. The last
  step sometimes reports **errors even though SSH access was enabled**, so try to connect (for example
  `ssh root@169.254.199.99`) before you assume it failed.
- **Alternative method:** the [Enable SSH guide on Bimmerfest](https://www.bimmerfest.com/threads/enable-ssh.1495527/) has also been successfully tested by a community member.
- **Root password:** it can be looked up in this forum thread:
  [SSH access guide (supramkv.com)](https://www.supramkv.com/threads/ssh-access-guide-supra-nbtevo-headunit.24190/).
  The thread is about the NBT Evo in the Toyota Supra; the root password is given there.

Unlocking SSH changes the head unit's configuration. As with everything here, you do it at your own risk.

If you type commands on the head unit yourself: do not run `/sbin/shutdown` there. On one car it left the head unit
unable to start until the car battery was disconnected. To restart the head unit, use *Restart NBT* on the page or in the installer (see
[src/idrive/reboot/README.md](src/idrive/reboot/README.md)). The installer and this project's programs never run that
command.

## Install

1. Download the installer from [Releases](../../releases): `NBT-AndroidAuto-Installer.exe` (Windows) or the macOS app.
   Alternatively run the Python version: `pip install "paramiko>=3.4,<4"`, then `python installer/nbt_aa_installer.py`
   with the `payload/` folder from the release next to it.
2. Connect the ENET cable, ignition on, enter IP address and root password, click **Install / Update**.
3. Restart the head unit: answer the installer's question with yes, or click **Restart NBT** in the installer. Without a restart the menu entry does not appear.
4. Plug in the phone and choose **Multimedia → Android Auto**.

The installer writes only two folders (`/var/opt/hmi/data/rw/NbtAndroidAutoRT/` and
`/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto/`), verifies every file byte by byte and can uninstall them again. It
never stores your password. Details: [installer/README.md](installer/README.md).

**Unsigned binaries:** the Windows .exe is not code-signed yet, so Windows 11 *Smart App Control* may block it. Use the
Python version in that case; please do not switch off Smart App Control for this. The macOS app is not notarized: open
it with right-click → Open.

## Reporting problems

Use **Save diagnostic logs** in the installer and attach the ZIP to a
[bug report](../../issues/new?template=bug_report.md). Please include car model, build year, NBT software level and
phone model.

## How it works (short)

```
Android phone ──USB/AOA──▶ oneplus_native (Android Auto protocol, TLS) ──▶ annexb.fifo (H.264)
                                                                         ▼
                              nbt_decoder ──▶ the head unit's NVIDIA video interface (1280x480, own window)
nbt_knob    ── watches iDrive controller events (MOST, CCS) ──▶ input.fifo ──▶ keys for the phone
nbt_aa_wms, nbt_ipod_tap, nbt_aa_ipod ── the phone's sound, titles and cover as an Apple entry under Multimedia
nbt_cluster ── navigation state from the phone ──▶ instrument cluster (HUDTerminal)
NbtAndroidAuto (HMI plugin) ── menu entry, status page, buttons, autostart via boot.sh
```

More: [DECODER.md](https://github.com/amoghmunikote/car-docs/blob/main/nbt-android-auto/DECODER.md),
[HW-VIDEO-PATH.md](https://github.com/amoghmunikote/car-docs/blob/main/nbt-android-auto/HW-VIDEO-PATH.md) (the stock player path of earlier versions),
[CLUSTER-HUDTERMINAL.md](https://github.com/amoghmunikote/car-docs/blob/main/nbt-android-auto/CLUSTER-HUDTERMINAL.md), [ANDROID-AUTO.md](https://github.com/amoghmunikote/car-docs/blob/main/nbt-android-auto/ANDROID-AUTO.md). Older experiments (PNG pipeline, WAL sprites, first hello-world plugin)
are kept in [experiments/](experiments/); the development log is in [car-docs history](https://github.com/amoghmunikote/car-docs/tree/main/nbt-android-auto/history).

## Repository layout

| Path | Content |
|---|---|
| `src/common/` | `nbt_common.h`: the clock and the paths of the files the programs share |
| `src/session/` | Android Auto session: USB/AOA, video capture, sound and microphone glue, `native_service`, stock-player helpers |
| `src/tls/` | TLS over USB and the Mbed TLS crypto backend for the NBT-AAD core |
| `src/audio/` | Phone sound in the car: A2I player, iPod-over-Bluetooth mode, Bluetooth title injection, `a2i/` for usb-sound |
| `src/diagnostics/` | Read-only probes used while exploring the head unit |
| `tests/` | Offline tests (QNX VM / PC); `tests/car/` for the MOST / transliteration helpers |
| `src/car/` | iDrive controller (`nbt_knob`), hardware video switch (`nbt_hwvideo`), cluster guidance (`nbt_cluster`) |
| `src/decoder/` | `nbt_decoder`: the 1280-wide picture (GPLv3, from valinet's fork) |
| `src/idrive/` | HMI plugin (menu entry and page) and its resources; `reboot/` = `nbt_reset` (GPLv3, from valinet's fork) |
| `installer/` | Installer app (Python/Tk, Windows/macOS/Linux) and payload builder |
| `scripts/build/` | Building the package in the QNX 6.5.0 VM (`build_all.py`) |
| `scripts/car/` | Shell scripts that run on the head unit (boot, restart, installs, read-only probes) |
| `scripts/host/` | Laptop tools (PowerShell / Python): SSH setup, uploading to the car, offline inspection |
| `scripts/test/` | Offline tests run in the QNX VM |
| `tools/` | SSH session helper for development on the car |
| `patches/` | Small patches to the upstream NBT-AAD core |
| (`car-docs` repo) | Technical documentation and development log, kept in a separate repository: <https://github.com/amoghmunikote/car-docs/tree/main/nbt-android-auto/> |
| `experiments/` | Past experiments, not part of the product (some crashed the head unit), kept for reference |

**Where to start reading the code:** [src/README.md](src/README.md) maps every program on the head unit to its source
files and shows how they work together.

## Contributing

Help is very welcome, especially for **sound on more phones and cars, navigation prompts** and other NBT software
levels. Everything can be
built from this repository with one command in a QNX 6.5.0 VM (`scripts/build/build_all.py`). Start with
[CONTRIBUTING.md](CONTRIBUTING.md) and [DEVELOPMENT.md](https://github.com/amoghmunikote/car-docs/blob/main/nbt-android-auto/DEVELOPMENT.md).

## Support and contact

If this project is useful to you, donations are very welcome via **PayPal** to **androidauto.nbt@proton.me**.
The same address is also the place to reach me with questions or suggestions.

## What's next

Ported from valinet's fork (see [CHANGELOG.md](CHANGELOG.md), "Unreleased"): night mode, parking assistant, hold BACK,
Android Auto microphone and assistant long press, plus the sound-over-USB flags. All compiled with the QNX 6.5 compiler
only, none driven in a car yet. Open:
- **Restart NBT from the head unit** ("Gateway not reachable"): find out why `nbt_reset` cannot reach the gateway from the
  head unit (routing), or send the reset by another route.
- **Test and fix what is untested:** exit icon to MENU, 3-second voice hold (and what dismisses the Assistant), 60 fps
  on Android Auto, always-on hardware decoding, `usb-sound.f6` on an F07.
- **Prompts over the radio** and **pause the phone's music during calls**: need the source id of the project's Apple
  entry from the `[Source]` log lines.
- **Android Auto: calls, the assistant and the car's microphone through the car.** Today calls run over the phone's
  normal Bluetooth connection.
- **Navigation prompts through the car speakers.**
- **Sound without Bluetooth**, keeping the page with title, cover and skip keys.
- **USB drop-outs** on some cars and phones ([#9](https://github.com/JayJay3071/nbt-android-auto/issues/9)).

## Credits

- **Valentin Radu** ([valinet/nbt-android-auto](https://github.com/valinet/nbt-android-auto)) wrote most of what is
  new since 2026.11.24.2:
  - `nbt_decoder`: the picture through the head unit's NVIDIA video interface, the sharp full-width mode and decoding
    by the car's own H.264 decoder;
  - `nbt_carplay`: wired CarPlay (removed from this branch on 2026-11-29, still in the history);
  - `nbt_reset`: the restart of the head unit from the page;
  - how the service keeps the decoder running, the page's buttons, and findings this project uses: iDrive performs
    each focus event only about ten times per start, every id in a page file has to be unique, and a longer wait on
    USB reads.

  - the night mode, parking assistant, hold-BACK and Android Auto microphone code ported on 2026-11-28 (his permission
    for these files under GPL-3.0-only is still to be confirmed, see [NOTICE.md](NOTICE.md));

  He also gave this project the permission to ship his programs in its releases. Thank you, Valentin!
- **NBT-AAD** by nanaisu and its contributors
  ([Sq00ky/Supra-iDrive6-Android-Auto](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)): the Android Auto
  protocol core and the controller code come from there. Without NBT-AAD this project would not exist. Thank you!
- Everyone who tests, reports and explains things in the issues.

## License

- **The code written for this project** is licensed under the [GNU General Public License version 3](LICENSE-GPL-3.0.txt)
  (`GPL-3.0-only`), with a permission to combine it with NBT-AAD and the head unit's libraries.
- **Valentin Radu's programs** (`nbt_decoder`, `nbt_reset`) are GPL-3.0-only as well.
- **The NBT-AAD parts** are under the
  [PolyForm Noncommercial License 1.0.0](LICENSE-PolyForm-Noncommercial-1.0.0.md).
- **Releases (installer and payload)** contain NBT-AAD code and are distributed under the PolyForm Noncommercial
  License: free for private and other noncommercial use, **no commercial use** (for example selling it or selling it
  pre-installed). Valentin Radu's programs are in them under his
  [permission for binary releases](PERMISSION-valinet-binary-releases.txt).

Which file is under which license, and the third-party notices: [NOTICE.md](NOTICE.md), overview in
[LICENSE.md](LICENSE.md).

Required Notice: Copyright (c) 2026 Valentin Radu <valentin.radu@valinet.ro>

Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)

## Disclaimer

This is an unofficial hobby project. It is not affiliated with, endorsed by or connected to BMW AG, Google LLC or
Harman. BMW, iDrive and Android Auto are trademarks of their respective owners.

You modify your car's head unit **at your own risk**. There is no warranty of any kind; the authors are not liable for
damage to your car, head unit, phone or anything else, or for warranty claims you may lose. During development, wrong
experiments crashed and restarted the head unit; the published package avoids those paths, but it has been tested on
one car only. Do not operate the phone or the system while driving in a way that distracts you; follow your local
traffic laws.

---

## Deutsch

**NBT Android Auto** bringt kabelgebundenes Android Auto auf das **originale BMW NBT** (QNX, x86), ohne Zusatzhardware:
scharfes Vollbild mit 1280 Pixeln Breite, Bedienung mit dem iDrive-Controller, Musik mit Titel und Cover, Abbiegehinweise
im Tacho. **Apple CarPlay wurde am 29.11.2026 entfernt** (nur noch in der Git-Historie).
So sieht es im Auto aus: [Video auf Instagram](https://www.instagram.com/reel/DfkW1wYsB__/).

- **Voraussetzungen:** originales NBT (kein NBT Evo), SSH-Root-Zugang mit Passwort, ENET-Kabel.
- **SSH freischalten:** SSH muss zuerst einmal gepatcht werden. Beim Entwickler ging das mit dem **FeatureInstaller**.
  Das braucht teils mehrere Anläufe, und der letzte Schritt meldet teils Fehler, obwohl SSH geklappt hat. Also einfach
  die Verbindung testen. Das root-Passwort steht in diesem
  [Forum-Thread](https://www.supramkv.com/threads/ssh-access-guide-supra-nbtevo-headunit.24190/).
- **Installation:** Installer aus den [Releases](../../releases) laden und der Anleitung in
  [installer/README.md](installer/README.md) folgen.
- **Stand 29.11.2026 (noch nicht im Auto getestet):** Hardware-Decoder immer an, 60 Bilder pro Sekunde als Standard
  (`decoder.30fps` für 30), das BMW-Symbol in Android Auto öffnet das iDrive-Hauptmenü, 3 Sekunden Sprachtaste halten
  startet den Assistenten, das Lenkrad-Rädchen springt nicht mehr zum nächsten Titel. Die Einstellungsseite und der
  Decoder-Knopf im Menü sind entfernt; die Schalter sind jetzt Dateien im Paketordner.
- **Ton:** Die Musik des Telefons läuft über die Lautsprecher und erscheint unter Multimedia mit Titel, Cover und Skip.
  Dafür muss das Telefon zusätzlich per Bluetooth verbunden sein. Bilder dazu: [Sound](#sound).
- **Einschränkungen:** „NBT neu starten“ meldet teils „Gateway nicht erreichbar“, Navi-Ansagen von Android Auto laufen
  weiter über das Telefon per Bluetooth, getestet mit einem Auto (F07, 2014) und einem Android-Telefon.
  **Nie `shutdown` auf dem Gerät ausführen.**
- **Nutzung auf eigene Gefahr**, keine Gewähr.
- **Lizenz:** Der eigene Code des Projekts steht unter GPLv3, ebenso die Programme von Valentin Radu. Die Teile aus
  NBT-AAD und die fertigen Releases stehen unter PolyForm Noncommercial 1.0.0, also keine kommerzielle Nutzung.
- **Als Nächstes:** „NBT neu starten“ reparieren, alles Neue im Auto testen, Telefon, Assistent und Mikrofon über das
  Auto, Navi-Ansagen über die Lautsprecher, Ton ohne Bluetooth.
- Mitmachen ist ausdrücklich erwünscht: [CONTRIBUTING.md](CONTRIBUTING.md). Issues und Pull Requests gern auf Deutsch
  oder Englisch.
- **Spenden und Kontakt:** Wer das Projekt unterstützen möchte, kann gern per **PayPal** an
  **androidauto.nbt@proton.me** spenden. Über dieselbe Adresse erreichst du mich auch bei Fragen oder Vorschlägen.
