/* nbt_common.h: what the programs of the package share (C and C++, header only).
 *
 * - nbt_now_ms() / nbt_now_us(): the monotonic clock every program uses for its timers.
 * - The files the programs use to talk to each other. A path used by more than one program belongs here, so a
 *   writer and its readers cannot drift apart. Shell scripts (scripts/car/nbt-aa-*.sh) still spell them out.
 *     NBT_RAM_*        small files in /fs/ram3 (RAM, gone at reboot)
 *     NBT_RUNTIME_DIR  the session's runtime folder (FIFOs, nav.state, media.state, ...)
 *     NBT_PKG_DIR      the installed package: programs, settings files (flag files such as hud-track.on)
 * - nbt_read_int(): the first number in a small text file ('{"gear":2}' -> 2), -1 if there is none.
 */
#ifndef NBT_COMMON_H
#define NBT_COMMON_H

#include <fcntl.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define NBT_RUNTIME_DIR "/fs/ram3/nbt-aa-native"
#define NBT_PKG_DIR "/var/opt/hmi/data/rw/NbtAndroidAutoRT"

/* HMI plugin <-> native_service / nbt_decoder / nbt_knob / nbt_cluster */
#define NBT_RAM_STATE "/fs/ram3/nbt-aa-state"           /* native_service: session state for the page */
#define NBT_RAM_REQUEST "/fs/ram3/nbt-aa-request"       /* plugin: the page asks for a session */
#define NBT_RAM_HIDDEN "/fs/ram3/nbt-aa-hidden"         /* plugin: our picture is not on screen */
#define NBT_RAM_LEAVE "/fs/ram3/nbt-aa-leave"
#define NBT_RAM_SHOW "/fs/ram3/nbt-aa-show"             /* any program: bring Android Auto to the front */
#define NBT_RAM_MENU "/fs/ram3/nbt-aa-menu"
#define NBT_RAM_HMI_KEY "/fs/ram3/nbt-aa-hmi-key"       /* plugin -> nbt_knob: send a controller key to iDrive */
#define NBT_RAM_PLUGIN_LOG "/fs/ram3/nbt-aa-plugin.log"
/* car data the plugin reads from CDS */
#define NBT_RAM_PDC "/fs/ram3/nbt-aa-pdc"               /* sensors.PDCStatus: 1 on, 2 off */
#define NBT_RAM_GEAR "/fs/ram3/nbt-aa-gear"             /* driving.gear: 2 reverse */
#define NBT_RAM_HEADLIGHTS "/fs/ram3/nbt-aa-headlights" /* controls.headlights: night mode */
/* nbt_knob */
#define NBT_RAM_CALL "/fs/ram3/nbt-aa-call"             /* a call connection is up */
#define NBT_RAM_SOURCE "/fs/ram3/nbt-aa-source"         /* the car's main audio source (hex) */
#define NBT_RAM_VOLUME "/fs/ram3/nbt-aa-volume"
#define NBT_RAM_ROLLER "/fs/ram3/nbt-aa-roller"
/* session */
#define NBT_RAM_MIC "/fs/ram3/nbt-aa-mic"

#ifdef __cplusplus
#define NBT_INLINE inline
#else
#define NBT_INLINE __inline__
#endif

static NBT_INLINE long long nbt_now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static NBT_INLINE long long nbt_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static NBT_INLINE int nbt_read_int(const char* path)
{
    char text[64];
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    text[n > 0 ? n : 0] = 0;
    const char* d = text;
    while (*d && (*d < '0' || *d > '9'))
        ++d;
    return *d ? atoi(d) : -1;
}

#endif
