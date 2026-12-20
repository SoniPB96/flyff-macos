// Miles Sound System (RAD) stream API subset - owned by the "mss" work package. Implementation: compat/src/sound_mss.cpp,
// on the miniaudio engine of compat/src/sound_miniaudio.mm. These are the 13 AIL_* functions DC's Neuz.exe imports from
// mss32.dll, i.e. what the v19 base's _Common/Music2.cpp calls. Signatures, types and constants as in RAD's mss.h 8.0b
// (game tree: _Common/mss.h, the version the v19 sources were written against: master volume is F32 0..1).
//
// RAD's mss.h cannot be compiled by the port: with WIN32 defined it typedefs HWND, HINSTANCE, ULONG_PTR and HWAVEOUT
// differently from the port's Win32 types. This header therefore takes over RAD's include guards (MSS_H, MSS_VERSION):
// force-included before the game's sources, it turns every later #include "mss.h" into a no-op. If a RAD mss.h was
// included first instead, everything here is skipped and RAD's declarations are used - same extern "C" names.
// Plain C types only, never `long`: also compiled without the prefix (sound_mss.cpp).
#pragma once
#ifndef MSS_H
#define MSS_H
#ifndef MSS_VERSION
#define MSS_VERSION "8.0b"
#endif

typedef signed int S32;    // RAD: macros; typedefs here so they cannot clash with anything compiled later
typedef unsigned int U32;
typedef float F32;
typedef struct _DIG_DRIVER* HDIGDRIVER;
typedef struct _STREAM* HSTREAM;

// AIL_stream_status values (SAMPLE.status flags)
#define SMP_FREE 0x0001                // sample is available for allocation
#define SMP_DONE 0x0002                // finished playing, or never started
#define SMP_PLAYING 0x0004
#define SMP_STOPPED 0x0008             // paused (AIL_pause_stream(s, 1))
#define SMP_PLAYINGBUTRELEASED 0x0010  // never returned here

// `channel` argument of AIL_open_digital_driver (accepted, ignored: output is the port's stereo mixer)
typedef enum { MSS_MC_INVALID = 0, MSS_MC_MONO = 1, MSS_MC_STEREO = 2, MSS_MC_USE_SYSTEM_CONFIG = 0x10 } MSS_MC_SPEC;

#ifdef __cplusplus
extern "C" {
#endif
S32 AIL_startup(void);
void AIL_shutdown(void);
char* AIL_last_error(void);
HDIGDRIVER AIL_open_digital_driver(U32 frequency, S32 bits, S32 channel, U32 flags);
void AIL_close_digital_driver(HDIGDRIVER dig);
void AIL_set_digital_master_volume_level(HDIGDRIVER dig, F32 master_volume);
HSTREAM AIL_open_stream(HDIGDRIVER dig, char const* filename, S32 stream_mem);
void AIL_close_stream(HSTREAM stream);
S32 AIL_service_stream(HSTREAM stream, S32 fillup);
void AIL_start_stream(HSTREAM stream);
void AIL_pause_stream(HSTREAM stream, S32 onoff);
void AIL_set_stream_loop_count(HSTREAM stream, S32 count);
S32 AIL_stream_status(HSTREAM stream);
#ifdef __cplusplus
}
#endif
#endif  // MSS_H
