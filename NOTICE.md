# Notices

Two licences apply, by file. A file's `SPDX-License-Identifier` line decides where it has one.

## GPLv3 parts

Licensed under the GNU General Public License version 3 ([LICENSE](LICENSE)): the files marked `GPL-3.0-only`.
Copyright (C) 2026 Valentin Radu and the contributors of [nbt-aacp](https://github.com/valinet/nbt-aacp).

## PolyForm Noncommercial parts

Licensed under the PolyForm Noncommercial License 1.0.0
([text](src/android_auto/LICENSE.NBT-AAD.md)): the files marked `PolyForm-Noncommercial-1.0.0`, and the files of
nbt-aacp without an SPDX line, as in that project.

Required Notice: Copyright (c) 2026 the NBT Android Auto contributors

From NBT-AAD by nanaisu, <https://github.com/Sq00ky/Supra-iDrive6-Android-Auto>, under the same licence:

- `src/platform/`
- `src/android_auto/aa_cryptor.hpp`, `aa_cryptor_mbedtls.cpp`, `oneplus_aoa.c`, `tls_usb_probe.cpp`
- `src/service/accessory_window.c`
- the Android Auto protocol core, which the build fetches at commit `41975f2` and changes with
  `scripts/aa_session_overlay.py` and `patches/`; it is part of the `nbt_androidauto` binary

Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)

## Fetched by the build, not in this repository

- **Mbed TLS 3.6.7** (<https://github.com/Mbed-TLS/mbedtls>), Copyright The Mbed TLS Contributors, Apache License 2.0.
- **FFmpeg 2.8.22** (<https://ffmpeg.org/>), H.264 decoder only, no GPL or non-free parts, LGPL 2.1 or later.
  `scripts/ffmpeg_qnx.py`, `scripts/build_qnx.py` and `src/video/ffmpeg/` rebuild the same libraries, so `nbt_decoder` can
  be relinked against a modified FFmpeg. libvdpau's header in `src/video/ffmpeg/vdpau/` is under its MIT licence
  (notice in the file).
