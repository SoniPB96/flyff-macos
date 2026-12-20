// Miles Sound System stream API (compat/ff_api_mss.h) on the port's miniaudio engine (ffsnd_*, compat/ff_api_sound.h):
// a stream is an ffsnd stream voice (decoded while it plays by miniaudio's resource manager: WAV, MP3, FLAC, Ogg Vorbis
// through stb_vorbis; '\\' in paths works, relative to the working directory). No second audio device is opened.
// Compiled WITHOUT the prefix ("plain" in build/mss.sources), like sound_miniaudio.mm.
//
// Semantics (Miles 8 documentation):
//   AIL_open_digital_driver   ffsnd_init (reference counted, shared with the DirectSound replacement); frequency, bits,
//                             channel and flags are ignored - the port mixes in float at the output device's rate.
//   AIL_open_stream           status SMP_DONE until started; stream_mem is ignored (miniaudio pages the decoded data).
//   AIL_start_stream          (re)starts from the beginning -> SMP_PLAYING.
//   AIL_pause_stream(s, 1/0)  SMP_PLAYING -> SMP_STOPPED (position kept) / SMP_STOPPED -> SMP_PLAYING.
//   AIL_set_stream_loop_count 0 = loop forever, n = play n times (default 1); also while playing.
//   AIL_stream_status         SMP_DONE / SMP_PLAYING / SMP_STOPPED; -1 for a NULL handle.
//   AIL_service_stream        returns 0; buffering runs on miniaudio's own thread, nothing to do here.
//   AIL_set_digital_master_volume_level  linear F32 0..1 (clamped) for every stream of the driver.
//   AIL_close_digital_driver  also closes the driver's streams that are still open.
//   AIL_shutdown              no-op: drivers left open stay open (and keep the output) until they are closed.
#include "../ff_api_mss.h"
#include "../ff_api_sound.h"
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>

struct _DIG_DRIVER {
    float master = 1.0f;
    std::vector<HSTREAM> streams;
};

struct _STREAM {
    HDIGDRIVER dig;
    ffsnd_voice* voice;
    S32 loops;   // 0 = forever
    S32 played;  // passes completed since AIL_start_stream
    S32 status;
};

static std::mutex g_lock;  // ponytail: one lock for all drivers/streams; Miles' API is thread safe, the game calls it rarely
static char g_error[256];

// From frame 0. Stopping first matters: miniaudio flags a finished sound "at end" one mix period before it stops it,
// and ma_sound_start ignores a sound that is still in the started state.
static void restart(HSTREAM s) {
    ffsnd_voice_stop(s->voice);
    ffsnd_voice_rewind(s->voice);
    s->status = ffsnd_voice_play(s->voice, s->loops == 0) == 0 ? SMP_PLAYING : SMP_DONE;
}

// A stream that reached its end: next pass if its loop count asks for one, else SMP_DONE.
// ponytail: finite loop counts > 1 restart only here, i.e. when the game polls AIL_stream_status/AIL_service_stream
// (gap of one poll + one mix period; if the restart races the mixer thread's own stop, one pass is skipped).
// Loop counts 0 and 1 are exact (miniaudio loops/ends by itself). Upgrade path: a looping ma_data_source that
// counts passes, if a caller ever relies on n > 1 without polling.
static void update(HSTREAM s) {
    if (s->status != SMP_PLAYING || ffsnd_voice_playing(s->voice)) return;
    if (s->loops != 0 && ++s->played < s->loops)
        restart(s);
    else
        s->status = SMP_DONE;
}

static void close_stream(HSTREAM s) {  // g_lock held
    std::vector<HSTREAM>& v = s->dig->streams;
    v.erase(std::remove(v.begin(), v.end(), s), v.end());
    ffsnd_voice_destroy(s->voice);
    delete s;
}

extern "C" S32 AIL_startup(void) { return 1; }
extern "C" void AIL_shutdown(void) {}
extern "C" char* AIL_last_error(void) { return g_error; }

extern "C" HDIGDRIVER AIL_open_digital_driver(U32, S32, S32, U32) {
    if (ffsnd_init() != 0) {
        snprintf(g_error, sizeof g_error, "No audio output device could be opened.");
        return NULL;
    }
    return new _DIG_DRIVER;
}

extern "C" void AIL_close_digital_driver(HDIGDRIVER dig) {
    if (!dig) return;
    {
        std::lock_guard<std::mutex> l(g_lock);
        while (!dig->streams.empty()) close_stream(dig->streams.back());
        delete dig;
    }
    ffsnd_shutdown();
}

extern "C" void AIL_set_digital_master_volume_level(HDIGDRIVER dig, F32 volume) {
    if (!dig) return;
    std::lock_guard<std::mutex> l(g_lock);
    dig->master = std::min(std::max(volume, 0.0f), 1.0f);
    for (HSTREAM s : dig->streams) ffsnd_voice_set_volume(s->voice, dig->master);
}

extern "C" HSTREAM AIL_open_stream(HDIGDRIVER dig, char const* filename, S32) {
    if (!dig || !filename) {
        snprintf(g_error, sizeof g_error, "Invalid driver or file name.");
        return NULL;
    }
    ffsnd_voice* v = ffsnd_voice_open_stream(filename);
    if (!v) {
        snprintf(g_error, sizeof g_error, "Unable to open or decode stream file %s.", filename);
        return NULL;
    }
    std::lock_guard<std::mutex> l(g_lock);
    ffsnd_voice_set_volume(v, dig->master);
    HSTREAM s = new _STREAM{dig, v, 1, 0, SMP_DONE};
    dig->streams.push_back(s);
    return s;
}

extern "C" void AIL_close_stream(HSTREAM s) {
    if (!s) return;
    std::lock_guard<std::mutex> l(g_lock);
    close_stream(s);
}

extern "C" void AIL_start_stream(HSTREAM s) {
    if (!s) return;
    std::lock_guard<std::mutex> l(g_lock);
    s->played = 0;
    restart(s);
}

extern "C" void AIL_pause_stream(HSTREAM s, S32 onoff) {
    if (!s) return;
    std::lock_guard<std::mutex> l(g_lock);
    update(s);
    if (onoff && s->status == SMP_PLAYING) {
        ffsnd_voice_stop(s->voice);  // keeps the position
        s->status = SMP_STOPPED;
    } else if (!onoff && s->status == SMP_STOPPED) {
        ffsnd_voice_play(s->voice, s->loops == 0);
        s->status = SMP_PLAYING;
    }
}

extern "C" void AIL_set_stream_loop_count(HSTREAM s, S32 count) {
    if (!s) return;
    std::lock_guard<std::mutex> l(g_lock);
    update(s);
    s->loops = count < 0 ? 0 : count;
    if (s->status == SMP_PLAYING) ffsnd_voice_play(s->voice, s->loops == 0);  // playing: only switches looping
}

extern "C" S32 AIL_service_stream(HSTREAM s, S32) {
    if (!s) return 0;
    std::lock_guard<std::mutex> l(g_lock);
    update(s);
    return 0;
}

extern "C" S32 AIL_stream_status(HSTREAM s) {
    if (!s) return -1;
    std::lock_guard<std::mutex> l(g_lock);
    update(s);
    return s->status;
}
