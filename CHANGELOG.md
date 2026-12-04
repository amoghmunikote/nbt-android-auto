# Changelog

Versions are named after the build date of the installer payload.

## Unreleased

- **Hybrid sound (package file `usb-sound.auto`, compiled only, not car-tested):** decided per session in `native_service`. A phone connected by Bluetooth (`/fs/avrcp0` exists) gets the iPod path as before, with title, cover and skip keys in iDrive; without Bluetooth the session plays over USB (connection `b8`, or `f6` when `usb-sound.f6` is there too). A session waits up to 5 s (`NBT_HYBRID_WAIT_MS`) for the Bluetooth link first. A Bluetooth connection that comes later is used from the next session on; `bt-audio` still forces the Bluetooth path. `boot.sh` copies the file and reports it.

- **Sound after the reversing gear (adityadroid, compiled only, not car-tested):** `nbt_knob` sees connection b8 leave the car's source table while `audioconn` has it built and no call or other interrupting connection is up, and flags `route-lost` (at most every 5 s; b8 route only); the session's main loop (`aa_audio::poll`) then asks for b8 again through `BrowserAudio::refocus`. `audio-route.failed` no longer sends the rest of the boot to the normal path, and `audioconn` retries 6 times (~56 s) instead of 2: shortly after boot the car refuses b8 (MOST ERROR 42) and grants it later.
- **Call pause: the driver's choice wins (idea from mbalous's interruption tracking, compiled only, not car-tested):** if the driver presses a controller key, or the car's main source changes, while we hold the phone paused for a call, the phone is not resumed when the call ends.
- **Single stream test for the reversing camera reset:** the file `dummy.off` in the package folder (already read by `nbt_decoder`) skips the placeholder stream, like valinet's decoder, so the window server's second slot is free for the camera; `boot.sh` now reports it. On this F07 a single stream lost its picture from the 5th frame on (2026-11-24), so check the picture first, then the camera. Reboot needed.

- **Two fixes from mbalous branches (compiled only, not car-tested):** (1) `find_phone` read the `usb` listing into a table of 16 devices and, with more devices, let the Vendor / Product / Class lines of the extra ones overwrite the last entry; the table is 64 now and a full table means no phone is picked (`fix/usb-enum-overflow`). (2) The live video queue budget counted the unpadded size of a picture, but the queue holds it padded to `NBT_AA_PAD` bytes; the budget check now uses the padded size (`fix/padded-video-queue-budget`). `aa_video_capture.cpp` only syntax-checks with the core headers present (they are not in this tree).
- **Wait for the phone after the accessory switch (`nbt_native_service`, idea from mbalous PR #40 / #44, compiled only, not car-tested):** after the AOA switch the service waits up to 5 s (polling every 100 ms) for exactly one `18d1:2d00/2d01` phone instead of looking once after 1 s; a slow re-enumeration no longer counts as a failed attempt. Not ported: his #56 (reset only if the failed target is unchanged), because we have no USB reset recovery; #55 and #47 live in a core file we do not have.
- **HUD / cluster distance (biofotis, car 2026-11-30; compiled only):** when the phone's distance text is empty or `0` (newer Android Auto) the number is built from the metres in the phone's unit (km / mi with one decimal, ft, yd, m); HUD street names with ` / ` show only the first name (the HUD drops the rest and a cut used to end in `/`).
- **Installer removes leftovers of removed features** (`nbt_carplay`, `apple-source`, the trip-box flags) on every install, as biofotis does for sound-path files after a head unit restart caused by stale files (car 2026-11-30).
- **Calls, ported from valinet's fork (2026-12-01, compiled only, not car-tested):** (1) the call pause waits until the source table has had no call and no other interrupting connection for 2 s before it resumes (ringing and talking are not one connection); (2) while a call connection is up `nbt_knob` keeps `/fs/ram3/nbt-aa-call`; when iDrive's call screen takes the screen from Android Auto, the plugin waits until the page has been off screen for 2.5 s, has `nbt_knob` send MENU and shows the page again 900 ms later (an iDrive key ends it for that call); (3) the volume popup says `Telephone call` and reads the telephone volume (maximum as one byte) during calls.
- **Trip computer box removed (2026-12-02):** the box over Android Auto is gone from `nbt_decoder` (the volume popup and the frame-rate counter stay), the trip feed in `nbt_knob` (`nbt-aa-tripkombi`, `NBT_TRIP`) and the plugin's CDS trip properties (`nbt-aa-trip`). Flags `panel-at-start`, `decoder.panelsize`, `decoder.panelx` / `panely` / `panelbg` / `panelflip` do nothing any more. Compiles; not car-tested.
- **Call pause (`nbt_knob`, 2026-12-02, compiled only, not car-tested):** a call connection (090 / 093 in the car's source table) while the phone is playing sends PAUSE (key 127) to the phone; 2 s after the call is gone PLAY (126), only if the phone is still paused. Needs a running session. `NBT_CALL_PAUSE=0` turns it off. Log lines `[Call] ...` in `knob.log`.
- **Non-Latin street names in the cluster / HUD (`nbt_cluster`, 2026-12-02, not car-tested):** Cyrillic and Greek are transliterated (`Тверская` -> `Tverskaya`), Latin Extended-A letters lose their marks (`Łódź` -> `Lódz`), the ISO-8859-15 letters Š š Ž ž Œ œ Ÿ and the euro sign keep their codes; everything else is still `?`. New `knob/translit_iso.hpp` with `knob/tests/test_translit.cpp`.

- **HUD mode (`nbt_cluster`): details taken from NBT-AAD's F15 profile and the car line of biofotis, not car-tested.** The panel is put on again every 5 s (it goes off by itself); the panel is switched on first, then (after 80 ms) the texts and the arrow; street names get 24 characters instead of 15 (and never end in `/`); the factory distance bar (`0x13`) counts down over the last 1000 m. The arrow drawing, its box (x 22..95, y 24..76) and colour 15 are unchanged. (2026-11-29, branch tier1-from-valinet, NOT built or run in a car)

- **Parking assistant: the picture comes back as an overlay (untested):** after the parking assistant ends over Android Auto the
  picture window is shown again by itself and nothing is sent to iDrive (no MENU, no hold), like NBT-AAD does. The old return
  (MENU, then the hold) reset the head unit twice in a car; it stays available with the package file `pdc-menu`. `pdc-passive`
  keeps the picture hidden until Multimedia -> Android Auto is chosen.
- **Reversing camera reset, attempt 2 (package file `pdc-release`, off by default, not car-tested):** `nbt_decoder` closes its car
  stream (window, buffers, FFmpeg context, hardware surfaces) as soon as the parking assistant comes up (the plugin's
  `/fs/ram3/nbt-aa-pdc`), so the camera's stream finds a free slot in the window server's two-stream table, and builds the
  stream again with the first key frame after PDC (the phone pauses its video meanwhile and sends the key frame, as with
  `bg-focus`, which `pdc-release` implies). Same idea as NBT-AAD's close-and-rebuild of the decoder context on the EVO. Risk
  (docs): a second stream in the same boot may get no picture; then Android Auto's picture stays away until a restart.
- **Reversing camera reset (test, package file `bg-focus`, off by default):** with Android Auto running the camera overwrites our
  video stream in the window server's two-slot table and the head unit resets after the camera (car-docs PDC-CRASH.md). With
  `bg-focus` the phone is told to pause its video while the picture is hidden (`NBT_AA_BG_FOCUS`, set by `native_service`) and
  `nbt_decoder` decodes nothing meanwhile and resumes at the next key frame (3 s limit). `boot.sh` now also copies
  `decoder.30fps` (the opt-out of 60 fps, which had no effect before) and `bg-focus` into the runtime folder. Not car-tested.
- **Apple CarPlay removed:** `src/carplay/` (`nbt_carplay`), its build steps, the lwIP / Monocypher fetching, the
  one-kind-of-phone-per-boot guard ("Restart the NBT first") and the CarPlay text are gone. Android Auto only. The code
  stays in the git history.
- **Menu:** the page is called "Android Auto"; the iDrive **settings page** (nine switches) and the **Decoder button**
  were removed. The switches are plain flag files in the package folder now.
- **Hardware decoding is always on** (`boot.sh`); `nbt_decoder` still falls back to the CPU by itself. **60 fps is the
  default** for the phone (`decoder.30fps` goes back to 30).
- **BMW exit icon** on Android Auto's home screen presses MENU in the HMI (`/fs/ram3/nbt-aa-menu`, read by `nbt_knob`).
- **Voice button:** a 3 second hold toggles the Google Assistant (start / dismiss), on by default.
- **Steering-wheel roller** no longer skips tracks (`NBT_WHEEL_UP` / `NBT_WHEEL_DOWN` default to 0).

## Unreleased, earlier (ported from valinet's fork, compiled with the QNX 6.5 gcc only, NOT run in a car)

- **Night mode (Android Auto):** the headlights stand in for day/night (`controls.headlights` from the car's data goes to
  `/fs/ram3/nbt-aa-headlights`; the session tells the phone), so maps go dark at night.
- **Parking assistant:** while it is on, the picture is hidden and not held; when it goes off over Android Auto /
  CarPlay, `nbt_knob` sends MENU to iDrive as the controller would (it stays on its parking screen otherwise) and the
  plugin brings the picture back. This is the first time `nbt_knob` sends anything to the car.
- **Hold BACK to show:** BACK held 700 ms (`NBT_BACK_LONG_MS`) while the picture is not on screen brings the session to
  the front (`/fs/ram3/nbt-aa-show`, which any program can create). Off with the file `hold-back-off`.
- **Android Auto car microphone + assistant:** Google Assistant hears the car's microphone (`aa_mic`, A2I
  `/output_multich_0`; `NBT_MIC=0` off). A long press of the steering-wheel voice button starts the Assistant (Android
  Auto) or Siri (CarPlay); a short press stays with BMW's voice control (`NBT_PTT_ASSISTANT=0` off).
- **Car audio source log (first step of prompts over the radio and call pause):** `nbt_knob` registers once at the
  source master 100E and logs its connection table and main-source changes (`[Source] 01 -> F6`, `[Source] call
  connection up: 090`) in `knob.log`; the main source also goes to `/fs/ram3/nbt-aa-source`. Nothing is switched.
  To do in the car: select the Apple entry under Multimedia and note its id from `knob.log`; make a call and note
  what the table shows. `NBT_SOURCE_LOG=0` turns it off.
- **Overlays (valinet's decoder, merged; not car-tested):** `nbt_decoder` is now valinet's version of 2026-11-28 with your
  F07 placeholder-stream fix kept. New over the picture: a volume / mute popup (shown by default; `decoder.novolume` hides
  it), a frame-rate counter (file `decoder.showfps`) and the trip-computer box (file `panel-at-start` shows it from the
  start of a session; `decoder.panelsize` = `full` / `small` / `trip` / `car`). Feeds: `nbt_knob` writes the volume and
  the cluster's trip data (`NBT_TRIP=0` off), the plugin writes the car's range, tank, temperatures and consumption.
  There is no iDrive menu for these yet: create the files in `/var/opt/hmi/data/rw/NbtAndroidAutoRT` over SSH.
- **CarPlay prompts over the radio (off until configured):** while another source than the Apple entry plays, CarPlay's
  navigation prompts go to `input_stereo_3` over connection `b8` (`nbt_knob` builds it, mutes the main source, removes
  it again). Switched on by the package file `apple-source` containing the car's source id of the Apple entry (from the
  `[Source]` lines of `knob.log`); without the file nothing changes.
- **Android Auto sound over USB without Bluetooth (opt-in `usb-sound`, not car-tested here):** the package file `usb-sound`
  makes Android Auto sessions play the phone's music, navigation voice and system sounds through the NBT-AAD
  browser-audio mixer into the A2I output `input_stereo_3`, with connection `0xb8` built by `audioconn` (PR #6 of the
  upstream repo by manakievska-source, car-tested there on an F07 and an X5 F15). No title, cover or skip keys, the radio
  is interrupted while it plays, the iPod entry is not offered for such a session (`nbt_ipod_tap` looks at
  `aa-usb-sound`). CarPlay keeps the iPod path; a refused route (`audio-route.failed`) or `bt-audio` falls back for the
  next session. Off by default: nothing changes without the file. Variant `usb-sound.f6`: the same, but connection `0xf6`
  (a main source, A2I `input_stereo_1`, as valinet's fork) instead of `0xb8`; `audioconn` accepts `f6` too. Not car-tested.
- **CarPlay sound over USB (opt-in, same file `usb-sound.f6`, not car-tested):** a CarPlay session then plays media into `input_stereo_1`
  itself (no FIFO, no iPod entry), `native_service` builds connection `f6` with `audioconn` and removes it after the session;
  prompts go to `input_stereo_3` over `b8` while another source plays.
- **CarPlay calls, first step (not car-tested):** `nbt_carplay` sends the telephony HID reports: key code CALL (5) = hook switch (answer),
  ENDCALL (6) = drop (end / decline); test line `echo "T 1" > input.fifo`. Package file `com-call` maps the COM hard key to CALL (5, or the code
  in the file) instead of iDrive's phone menu (applies to Android Auto too).
- **Calls, more (not car-tested):** the wheel's phone button (MOST 15/02 fkt 400, found by valinet) goes to the phone as key 79; CarPlay answers a
  ringing / held call (hook switch) and ends an active one (drop), from the iPhone's call state (`CallStateUpdate`, new in `cp_iap2.c`). The car's
  microphone gain follows clipping (the set gain is the most), and while a call is open and call / prompt sound was just played the mic is turned
  down (`NBT_CALL_ECHO=0` off, `NBT_CALL_ECHO_ATT` percent, default 15): a suppressor, not a real echo canceller. Siri / calls while another source
  plays build `b8` (mutes it) from the speech / mic state (`nbt_knob`, file `nbt-aa-aux` from `native_service`).
- **Settings menu in iDrive (not car-tested, new page in the plugin XML):** a button "Einstellungen" on the entry page opens a page with nine switches (60 fps,
  show frame rate, volume popup, info box at start, hold BACK, USB sound, USB sound f6, COM = call, Bluetooth sound). Each is a button that flips its flag file in the
  package directory (the files of FLAGS-AND-LOGS.md); the label shows "name: on / off". Built like the decoder button (inert page per switch,
  focus event back), so it only uses plugin calls already used here. Most flags apply after "Android Auto neu starten".
- **CarPlay direct audio:** the media rate is trimmed to the car's clock (queue level, at most 1.5 %, `NBT_CP_DRIFT=0` off); the log shows `rate trim`.
- **Wheel roller in f6 mode:** with sound on `f6` (`usb-sound.f6`, CarPlay over USB) `nbt_knob` sends roller up / down as previous / next (88 / 87) and
  the roller push as play / pause (85) while the car is on that source (valinet's handling, reduced; `NBT_WHEEL=0` off, `NBT_WHEEL_UP/DOWN/PUSH`).
- **60 fps (opt-in):** the package file `decoder.60fps` makes the session ask the phone for 60 pictures a second
  instead of 30 (patch 0004, valinet). Default unchanged; may load the head unit's CPU more.
- **Session robustness:** a stall of up to 15 s (was 5) freezes the picture instead of ending the session; USB reads wait
  20 s; pauses are logged as `AA_USB_PAUSE`.
- The plugin now starts itself when iDrive loads it (`PluginApp::start()`), as in valinet's fork.

## 2026.11.28 (pre-release)

Only the installer changed; the programs for the head unit are the ones of 2026.11.26, unchanged. The two additions
were tested on the PC against a simulated head unit and have not run on a car.

- **Installer: "Restart NBT" button.** After a confirmation it restarts the head unit the way the page's *Restart NBT*
  does: `nbt_reset` from the package sends the diagnostic reset through the car's gateway (address from the Gateway
  field, else the one stored on the head unit, else the search). After *Install / Update* the installer asks whether
  to restart now. Without a window: `--cli restart`. The package must be installed for it. Several users did not know
  how to restart the head unit after installing, and without a restart the menu entry does not appear.
- **Installer: versions and clock of the head unit in the log.** *Install / Update* and *Save diagnostic logs* show the
  NBT software version (from the system log), the HMI version (`/opt/hmi/data/ro/version.txt`) and the head unit's
  date and time; the diagnostic ZIP has them in `versions.txt`. A clock before 2020 gives a warning: with the date at
  1 January 2000 Android Auto drops the connection to the phone (two reports). This only reads on the head unit.

## 2026.11.26 (pre-release)

Driven in the developer's car on 2026-11-26 with the iPhone (CarPlay and plain Bluetooth sound) and with the Android
phone (Android Auto). On 2026-11-27 the previous installation was removed from the head unit, this version was
installed with its installer, and two iPhones (iPhone 17 Air, iPhone 16 Pro Max) were paired anew and used with
CarPlay.

- **Fix: the whole head unit restarted when a CarPlay session ended.** `nbt_carplay` gave every USB transfer to the
  head unit's USB stack (`io-usb`) with a time limit and ended without finishing the transfers that were still
  running. The stack then at times kept the timer of a transfer whose memory it had already released, crashed on its
  next timer tick (crash dump `/var/dump/io-usb.core.gz`), and the head unit restarted. Now no transfer has a time
  limit inside the stack, the waiting is done in `nbt_carplay`, and everything still running is ended before the
  program disconnects (`src/carplay/cp_usb.c`).
- **Sound: the order of Bluetooth and USB no longer matters.** The head unit asks only once per Bluetooth connection
  where the sound comes from. That place is now always this project's sound device: while no phone session runs it
  hands on the phone's own Bluetooth sound (and the phone's own titles are shown), with a session it delivers the
  session's sound. So a phone that is only connected by Bluetooth plays as usual, the CarPlay sound comes by itself
  when the cable is plugged in, and the Bluetooth sound comes back after unplugging. Switching Bluetooth off and on
  is no longer needed (`nbt_aa_wms`, `nbt_ipod_tap`, `nbt-aa-iap.sh`).
- **Fix: no sound for the rest of a Bluetooth connection.** The head unit's player reads the sound device once right
  after opening it and never again if that read fails; the device answered "nothing there" after one second while the
  phone was not playing yet. A read now waits until sound is there.
- **CarPlay, first pairing of an iPhone (tested with two iPhones on 2026-11-27):** the two RSA-2048 keys of the pair record are made
  once and stored at once, and so are the two identifiers the head unit shows the iPhone. Until now they were made
  again at every attempt (6 to 56 s per key on the head unit) and only stored after "Trust". An iPhone that dropped
  off USB during those seconds never got to the trust question
  ([#21](https://github.com/JayJay3071/nbt-android-auto/issues/21): more than 70 attempts). This is probably also why
  a first connection took 2 to 3 minutes. An iPhone that is already paired is not affected
  (`src/carplay/cp_lockdown.c`).
- **CarPlay, instrument cluster:** roundabouts are drawn with their exit (from the exit angle the iPhone sends, other
  exits as stubs), the lane guidance of Apple Maps is shown, and "proceed to the route" has its own state.
- **CarPlay sound:** lost sound packets are counted in the log.
- **Diagnostics:** the USB side of each session start and end (bus errors, unplug) is written to
  `logs/usb-events.txt` and saved with the logs.
- **Good to know: iPhone hotspot.** With the personal hotspot on, the iPhone in the developer's car kept dropping off
  USB every minute or so (the head unit's USB controller reports transfer errors on all endpoints, then the iPhone
  re-connects). With the hotspot off and low power mode on it ran a whole drive without a drop. The suspected reason,
  not measured: the phone then needs more power than the head unit's USB port delivers.
- **Licenses:** the eight files with parts from valinet's fork (the service, the page, the start and build scripts)
  are now GPL-3.0-only too; Valentin Radu agreed on 2026-11-25. In 2026.11.24.2 they were still under the PolyForm
  Noncommercial License. See [NOTICE.md](NOTICE.md).
- **CarPlay, first connection:** the README and docs/CARPLAY.md now say that the first connection of an iPhone takes
  2 to 3 minutes and ends with the iPhone's trust question; later connections take about 10 to 20 seconds.
- **Correction:** the "about 98 % CPU with CarPlay" in the README and in docs/CARPLAY.md of 2026.11.24.2 was one short
  sample taken during testing and does not hold. The load has not been measured properly yet; see the README's known
  limitations.

## 2026.11.24.2 (pre-release)

Wired CarPlay, a picture that uses every pixel of the display, and restart buttons. Most of what is new is the work
of **Valentin Radu** ([valinet's fork](https://github.com/valinet/nbt-android-auto)): the decoder `nbt_decoder` with
hardware decoding and the sharp full-width picture, the CarPlay program `nbt_carplay` with Siri, calls and the car's
microphone, the reset tool `nbt_reset`, and the way the service and the page use them. He also allowed this project
to ship them in its releases. Thank you, Valentin!

Everything in this release was tested in the developer's car (BMW F07 2014, OnePlus 7 Pro, iPhone 17 Air with
iOS 27), except three small things that were added afterwards and the installer:

- the lock against changing between an Android phone and an iPhone in one start of the head unit, with its text on
  the page;
- `nbt_decoder` rebuilt without the fork's trip computer box (decoding checked in the QNX VM);
- the frame rates as built-in defaults (the same values ran on the car, there set by two files).

The installer of this version was tested in the QNX VM (install, update, logs, uninstall in a test folder), not yet on
a car; its gateway search only against a stand-in.

**Update of 25 November:** this version was then installed with its installer in the developer's car and driven,
Android Auto and CarPlay for about an hour each, without problems. The three additions above, the lock between
Android phone and iPhone among them, were tested with it.

- **Wired CarPlay** ([docs/CARPLAY.md](docs/CARPLAY.md)): plug in an iPhone and choose
  *Multimedia → Android Auto / CarPlay*. Picture, iDrive controller, sound, Siri and calls with the car microphone,
  Apple Maps turn hints in the instrument cluster. No adapter: the NBT's own USB port and Apple chip are used.
  - **Sound like Android Auto's:** the CarPlay sound plays through the same Apple entry under Multimedia, with title,
    artist, album, cover and progress, also in the instrument cluster; skip works from iDrive, the steering wheel and
    the radio panel keys. For this the iPhone is paired by Bluetooth with **only "Audio"** enabled (Telephone 1 / 2
    off) and CarPlay is picked as the audio output on the iPhone.
  - Changes for this car and iOS 27: 16-bit NCM network format, sound into this project's sound path, titles and
    cover from iAP2, route guidance for the cluster.
- **Sharp picture, 1280 pixels wide** ([docs/DECODER.md](docs/DECODER.md)): `nbt_decoder` hands the phone's H.264 to the
  head unit's video interface directly. Every display pixel is a phone pixel (before: 800 pixels stretched to 1280),
  the phone's own 30 pictures a second, and the controller reacts faster. The picture always uses the whole display;
  the two picture modes are gone from the page.
  - **Decoder button** on the page: hardware (the car's own H.264 decoder, default after a first install) or software
    (CPU). Applies after a restart of the head unit.
  - The stock player path is still there: `touch decoder.off` in the package folder.
  - The car stream runs at 60 so that repeated pictures do not block the hand-over (was a `decoder.args` setting on
    the test car, now the default).
- **Restart NBT** button on the page (`nbt_reset`): restarts the whole head unit with a diagnostic reset through the
  car's gateway, after a confirmation. The installer looks up the gateway address and stores it (not yet tested on a
  car; without it the page says "Gateway not reachable").
- **One kind of phone per start of the head unit** (not yet tested on a car): changing between an Android phone and an
  iPhone in the same start ended the decoder and then the head unit on the test car. The service now refuses the
  second kind and the page says "Restart the NBT first".
- **USB pauses:** a session's USB reads wait 8 s instead of 2 s. Before, a read that gave up after 2 s ended the
  session before the service's own rule (5 s of silence) could apply. Failed transfers are logged
  (`AA_USB_IN_FAILED` / `AA_USB_OUT_FAILED`). Same idea as in valinet's fork; suggested by a user by mail.
- **Sound delay fixed:** the sound device now delivers 44.1 kHz. The head unit's player treated the 48 kHz stream as
  44.1 kHz, played 8 % too slow and fell behind by seconds.
- **Menu entry:** renamed to "Android Auto / CarPlay". iDrive performs each focus event only about ten times per
  start, which very likely is why the entry stopped opening Android Auto after a while on long drives; the page now
  has a pool of 400 events. Every id in the page file is unique (a doubled id made a button dead).
- **Installer:** ships `nbt_decoder`, `nbt_carplay` and `nbt_reset`, switches hardware decoding on with the first
  install, stores the gateway address, and the diagnostic logs include the decoder and CarPlay logs.
- Removed from the fork's decoder: the trip computer box over the picture (not yet tested on a car without it).

- **Licenses:** the code written for this project is now under the GNU GPL version 3 (`GPL-3.0-only`, was PolyForm
  Noncommercial), with a permission to combine it with NBT-AAD and the head unit's libraries. The NBT-AAD parts stay
  PolyForm Noncommercial, and so do the binary releases: no commercial use. Valentin Radu's programs are GPL-3.0-only
  in source and part of the binary releases under his permission of 2026-11-24. Everything is listed in
  [NOTICE.md](NOTICE.md) and [LICENSE.md](LICENSE.md).

Known limits: see [README.md](README.md#known-limitations).

## 2026.11.24 (pre-release)

The programs run in the developer's car (BMW F07 2014, OnePlus 7 Pro); built from this repository they are identical
to the ones on the car (checked 2026-11-24 with `scripts/build_all.py`). The installer itself was tested in the QNX VM
only, not yet on a car.

- **Installer:** installs the sound as
  "iPod over Bluetooth" (`nbt_aa_wms`, `nbt_ipod_tap`, `nbt_aa_ipod`, `iap.sh`) and the skip key map `mfl.map`;
  every install / update switches the sound mode on (removes `iap.off`); uninstall also stops the sound helpers;
  diagnostic logs include `iap.log`, `btipod.log`, `sound.log`. Plugin XML is written with LF line ends (as the HMI
  needs).

- **Android Auto sound through the car speakers, without Bluetooth audio from the phone:**
  - `nbt_a2i_play` plays the Android Auto media sound into the head unit's amplifier (A2I); 8 channels, the stock
    music player is paused while it plays (`sound.args`, `sound.nostop`).
  - **"iPod over Bluetooth" mode** (2026-11-24): the phone appears in iDrive as an Apple device "Android Auto" with
    title, artist, album, cover and length, also in the instrument cluster; skip works from iDrive and the steering
    wheel. Parts: `nbt_ipod_tap` (filter in front of the Bluetooth audio driver), `nbt_aa_ipod` (Apple driver stand-in),
    `nbt_aa_wms` (own SBC sound device), started by `scripts/nbt-aa-iap.sh`. The phone has to connect by Bluetooth
    while the service is already running (otherwise switch Bluetooth off and on once). Off: `touch $P/iap.off`.
  - Fixed: the music collection / media tab lost its sound because our video player ran with `-a0` in the shared
    media engine.
- **Fewer picture stalls and restarts:** video flow control and a frame-rate limit (NBT-AAD patch 0003): the phone never
  sends faster than the stock player shows; `fifo_http` waits longer for a slow player; a stalled player only restarts
  the video chain, not the session.
- **Keys:** radio panel skip keys control Android Auto media (`config/mfl.map`); media keys declared to the phone.
- **Menu entry:** more reliable focus handling (one hold event per level, fallback to the next level), accidental
  presses right after the page appears are ignored.
- **Diagnostics:** every service run keeps its logs in `$P/journal/` (newest 60), `$P/sessions.log` records why each
  session ended; `scripts/car-journal-collect.sh` fetches them in one go.
- Build: NBT-AAD patches numbered `patches/000N-*.patch`; `scripts/build_all.py` builds the new programs too.
- Past trials (iPod in the snap-in over USB, probes) moved to `experiments/ipod-usb-trials/`.

## 2026.11.10.2

Tested on the car (BMW F07 2014, OnePlus 7 Pro), including install with the installer.

- **Fewer drop-outs:** picking the "exit" icon in the Android Auto rail no longer ends the session ("connected but
  nothing works"); the projection is handed back to the phone after half a second.
- **Clean session end:** before stopping, the service now says goodbye to the phone (ByeBye). After a service restart
  the phone no longer stays stuck until Android Auto is force-stopped.
- **No false "replug the phone":** a session that ran for at least a minute no longer counts as a failed attempt.
- **More reliable menu entry:** the plugin sends at most one hold command per second (two commands 50 ms apart in the
  middle of an iDrive page animation were ignored).
- **Cluster:** smoother road shields and digits (anti-aliased), distances like "5.4" show correctly (the cluster font
  has no comma), the distance bar appears only below 1 km.
- **Diagnostics:** the restart snapshot now includes the session, decoder and video logs of the current boot.
- Fix: updating `nbt_cluster` while it was running failed ("Resource busy").
- Investigated and documented, not shipped: hardware decoding (`-wd 1`, more delay) and a map picture in the cluster
  (the 6WB cluster shows bitmaps only in the top line), see `docs/CLUSTER-HUDTERMINAL.md`.

## 2026.11.09

First release candidate: wired Android Auto with hardware video, iDrive controller, menu entry with autostart, cluster
turn-by-turn guidance, installer for Windows and Python.
