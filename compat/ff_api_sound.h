// Declarations owned by the "sound" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
// Also included (without the prefix) by compat/src/sound_miniaudio.mm: plain C types only, never `long`.
#pragma once
#include <stdint.h>

// ---------------------------------------------------------------- DirectSound constants the game passes
#define DSSCL_NORMAL 0x00000001
#define DSSCL_PRIORITY 0x00000002
#define DSBPLAY_LOOPING 0x00000001
#define DSBVOLUME_MIN (-10000)
#define DSBVOLUME_MAX 0

// ---------------------------------------------------------------- miniaudio backend (compat/src/sound_miniaudio.mm)
// Used by sound_dsutil.cpp (DirectSound classes) and sound_music.cpp (Miles music functions).
#ifdef __cplusplus
extern "C" {
#endif
// Reference counted: every successful ffsnd_init needs one ffsnd_shutdown. 0 = ok.
// Environment FF_AUDIO_BACKEND=null forces miniaudio's null backend (headless); if no real
// output device can be opened the null backend is used as well, so the game logic keeps running.
int ffsnd_init(void);
void ffsnd_shutdown(void);
typedef struct ffsnd_voice ffsnd_voice;
// PCM in memory (not copied: must outlive the voice; several voices may share it, like DuplicateSoundBuffer).
ffsnd_voice* ffsnd_voice_create_pcm(const void* pcm, uint32_t bytes, int bitsPerSample, int channels, int sampleRate);
// File decoded while it plays (WAV, MP3, FLAC, Ogg Vorbis). '\\' in the path is treated as '/'.
ffsnd_voice* ffsnd_voice_open_stream(const char* path);
void ffsnd_voice_destroy(ffsnd_voice* v);
int ffsnd_voice_play(ffsnd_voice* v, int loop);   // restarts from 0 only if the voice reached its end
void ffsnd_voice_stop(ffsnd_voice* v);            // keeps the position (DirectSound Stop)
void ffsnd_voice_rewind(ffsnd_voice* v);          // position 0 (SetCurrentPosition(0))
int ffsnd_voice_playing(ffsnd_voice* v);
void ffsnd_voice_set_volume(ffsnd_voice* v, float linear);
// DirectSound 3D buffer parameters, in DirectSound's coordinates with the game's fixed listener
// (origin, front (0,0,-1), top (0,1,0)). pos == NULL: at the listener (centre, no attenuation).
// Stereo panning by azimuth (DS3DALG_NO_VIRTUALIZATION), inverse distance attenuation (rolloff 1)
// beyond minDist, muted beyond maxDist (DSBCAPS_MUTE3DATMAXDISTANCE). No Doppler: the client never
// passes a velocity.
void ffsnd_voice_set_3d(ffsnd_voice* v, const float* pos, float minDist, float maxDist);
// Test/diagnostic hooks: frames mixed since ffsnd_init and peak |sample| per output channel since the last call.
uint64_t ffsnd_frames_mixed(void);
float ffsnd_take_peak(int channel);
uint32_t ffsnd_sample_rate(void);
#ifdef __cplusplus
}
#endif
