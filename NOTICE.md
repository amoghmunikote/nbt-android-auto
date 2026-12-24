# Notices

This project is licensed under the GNU General Public License version 3 ([LICENSE](LICENSE)), `GPL-3.0-only`.
Third-party parts listed below keep their own licences.

## Authors

- Copyright (C) 2026 Valentin Radu and the contributors of [nbt-aacp](https://github.com/amoghmunikote/nbt-android-auto).
- Copyright (C) 2026 the NBT Android Auto contributors.
- Copyright (c) 2026 nanaisu - [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto). Used here under the GPL
  by permission (upstream publishes it under PolyForm Noncommercial 1.0.0):
  - `src/platform/`
  - `src/android_auto/aa_cryptor.hpp`, `aa_cryptor_mbedtls.cpp`, `oneplus_aoa.c`, `tls_usb_probe.cpp`
  - `src/service/accessory_window.c`
  - the Android Auto protocol core, which the build fetches at commit `41975f2` and changes with
    `scripts/aa_session_overlay.py` and `patches/`; it is part of the `nbt_androidauto` binary

## Fetched by the build, not in this repository

- **Mbed TLS 3.6.7** (<https://github.com/Mbed-TLS/mbedtls>), Copyright The Mbed TLS Contributors, Apache License 2.0.
- **FFmpeg 2.8.22** (<https://ffmpeg.org/>), H.264 decoder only, no GPL or non-free parts, LGPL 2.1 or later.
  `scripts/ffmpeg_qnx.py`, `scripts/build_qnx.py` and `src/video/ffmpeg/` rebuild the same libraries, so `nbt_decoder` can
  be relinked against a modified FFmpeg. libvdpau's header in `src/video/ffmpeg/vdpau/` is under its MIT licence
  (notice in the file).
