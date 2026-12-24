# Source map

What runs on the head unit, which source files it is built from, and how the parts talk to each other. How to build: [installer/README.md](../installer/README.md#building).

## The processes on the NBT

```
boot.sh (src/service/nbt-aa-boot.sh, started by the HMI plugin 15 s after the HMI)
 ├─ native_service ............ supervisor: one session after the other
 │   ├─ accessory_window ...... keeps the car's own USB programs off the phone (whole service life)
 │   ├─ nbt_knob .............. iDrive controller (MOST, observe-only) ──▶ input.fifo
 │   ├─ nbt_decoder ........... annexb.fifo ▶ the picture on iDrive (kept across sessions)
 │   └─ per session: nbt_androidauto --switch-aa, then --capture-video
 │             USB (Android Open Accessory) ▶ TLS ▶ Android Auto ▶ H.264 ▶ annexb.fifo, sound ▶ the amplifier
 │             input.fifo ▶ controller ▶ phone; the car's microphone ▶ phone
 │             navigation status ▶ nav.state
 └─ nbt_cluster ............... nav.state ▶ instrument cluster (MOST HUDTerminal): arrow, distance, street, shields
libNbtWiredAuto.so (loader) ▶ libNbtWiredAutoMain.so (HMI plugin, slot A or B) ▶ page, settings, About, boot.sh
```

Runtime directory: `/fs/ram3/nbt-aa-native` (RAM). Installed package: `/var/opt/hmi/data/rw/NbtWiredAutoRT` (the
settings, and the slots `slot-a/` and `slot-b/`, each a complete version) and `/var/opt/hmi/data/rw/Plugins/NbtWiredAuto`
(the loader and the manifest).

## Folders

| Folder | What is in it |
|---|---|
| `common/` | `nbt_paths.h`: every RAM file and setting path, named once. |
| `service/` | `native_service`, `accessory_window`, and the shell scripts (boot, restart, GPU watch). |
| `android_auto/` | `nbt_androidauto`: USB, the session, sound and microphone. The protocol core is NBT-AAD's, fetched and patched by the build (`patches/`). |
| `controller/` | `nbt_knob`: the iDrive controller, steering wheel, car audio source and cluster lists. |
| `cluster/` | `nbt_cluster`: guidance in the instrument cluster and head-up display. |
| `video/` | `nbt_decoder`: H.264 to iDrive's screen, and the overlays. |
| `hmi/` | The iDrive plugin, its loader and `reboot/` (`nbt_reset`). |
| `platform/` | MOST/DSI client and controller decoding from NBT-AAD (GPL-3.0 by permission, copyright notices kept). |

Build and development scripts are in
[scripts/](../scripts), the installer in [installer/](../installer).

## Programs and their sources

| Program | Sources | Start reading at |
|---|---|---|
| `native_service` | `service/nbt_native_service.c` | Its file header: the session flow and the mode files. |
| `accessory_window` | `service/accessory_window.c` | |
| `nbt_androidauto` | `android_auto/` + the NBT-AAD core (41975f2, `patches/*.patch`, `scripts/aa_session_overlay.py`) | `android_auto/oneplus_aoa.c` (main), `android_auto/aa_video_capture.cpp` |
| `nbt_knob` | `controller/*.cpp` + `platform/` | `controller/nbt_knob.cpp` (main), `controller/knob.hpp` |
| `nbt_cluster` | `cluster/` + `platform/` | `cluster/nbt_cluster.cpp` |
| `nbt_decoder` | `video/*.c` + FFmpeg 2.8.22 (`video/ffmpeg/`, `scripts/ffmpeg_qnx.py`) | `video/nbt_decoder.c`, `video/decoder.h` |
| `libNbtWiredAutoMain.so` | `hmi/aa_entry_plugin.cpp`, `hmi/plugin_*.cpp`, `hmi/oe_*.cpp` | `hmi/plugin.hpp` |
| `libNbtWiredAuto.so` | `hmi/aa_loader.c` | Picks the slot, honours the USB stick and the broken mark. |

The plugin links against two libraries from your own head unit (see [installer/README.md](../installer/README.md#building)); its XML,
manifest and texts come from `hmi/NbtWiredAuto.xml`, `.manifest` and `make_aa_entry_resources.py`.

## Inside `android_auto/`

| Files | Layer |
|---|---|
| `oneplus_aoa.c`, `tls_usb_probe.cpp` | USB: the switch to accessory mode, reset, the transport. |
| `aa_video_capture.cpp` | The session: video, controller input, navigation status, night mode. |
| `aa_cryptor_mbedtls.cpp` | TLS with Mbed TLS, in place of the core's own. |
| `aa_media_out.cpp`, `hq_resample.h`, `aa_mic.cpp` | Music and prompts to the amplifier, the car's microphone. |

## Inside `controller/`

| File | Feature |
|---|---|
| `link.cpp`, `keys.cpp`, `wheel.cpp`, `volume.cpp` | Controller keys, steering wheel, volume and radio panel. |
| `app_keys.cpp` | MEDIA / RADIO / TEL / NAV open Android Auto's apps. |
| `audio_source.cpp`, `resume.cpp`, `session_start.cpp` | The car's audio source, pause and resume, session start and end. |
| `bluetooth.cpp` | Pairs the phone on the USB cable with the car's Bluetooth telephone and connects it, together with the session's Bluetooth channel. |
| `voice_button.cpp` | Google Assistant or BMW's voice control; the music paused during a Bluetooth call. |
| `cluster_menu.cpp`, `probe.cpp` | Cluster lists, `--probe` / `--trace`. |

## Inside `hmi/`

`aa_entry_plugin.cpp` is the Android Auto menu entry and what iDrive loads. `plugin_*.cpp` are its features (settings,
slots, calls, parking camera, car values, System page). `oe_*.cpp` take over iDrive's menu entry: find the HMI's own
classes in memory, hook them, restore them.
