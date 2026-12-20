// miniaudio backend for the DirectSound (dsutil) and Miles (music) replacements. Interface: compat/ff_api_sound.h.
// Compiled WITHOUT ff_prefix.h (miniaudio needs the real `long`), like the other .mm files:
//   xcrun clang++ -std=c++17 -O2 -arch arm64 -c compat/src/sound_miniaudio.mm
// Decoders: WAV, FLAC, MP3 (miniaudio built-ins) and Ogg Vorbis (stb_vorbis).
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "../third_party/miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"

#include "../ff_api_sound.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

struct ffsnd_voice {
    ma_sound sound;
    ma_audio_buffer_ref ref;  // PCM voices only
    float volume = 1.0f;
    float att = 1.0f;         // distance attenuation
    bool muted = false;       // beyond max distance
};

static std::mutex g_lock;
static int g_refs;
static ma_context g_ctx;
static ma_device g_dev;
static ma_engine g_eng;
static std::atomic<uint64_t> g_frames;
static std::atomic<uint32_t> g_peak[2];  // float bits

static void data_cb(ma_device* dev, void* out, const void*, ma_uint32 frames) {
    ma_engine_read_pcm_frames(&g_eng, out, frames, NULL);
    const float* f = (const float*)out;
    const ma_uint32 ch = dev->playback.channels;
    float peak[2] = {0, 0};
    for (ma_uint32 i = 0; i < frames * ch; i++) {
        ma_uint32 c = i % ch;
        if (c < 2 && fabsf(f[i]) > peak[c]) peak[c] = fabsf(f[i]);
    }
    for (int c = 0; c < 2; c++) {
        uint32_t bits;
        memcpy(&bits, &peak[c], 4);
        uint32_t old = g_peak[c].load();
        while (bits > old && !g_peak[c].compare_exchange_weak(old, bits)) {}  // positive floats order like their bits
    }
    g_frames += frames;
}

static bool open_device(const ma_backend* backends, ma_uint32 n) {
    if (ma_context_init(backends, n, NULL, &g_ctx) != MA_SUCCESS) return false;
    ma_device_config dc = ma_device_config_init(ma_device_type_playback);
    dc.playback.format = ma_format_f32;
    dc.playback.channels = 2;
    dc.sampleRate = 0;  // device native rate; DirectSound's 22 kHz primary format only described the mixer output
    dc.dataCallback = data_cb;
    if (ma_device_init(&g_ctx, &dc, &g_dev) == MA_SUCCESS) return true;
    ma_context_uninit(&g_ctx);
    return false;
}

extern "C" int ffsnd_init(void) {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_refs > 0) { g_refs++; return 0; }
    const char* env = getenv("FF_AUDIO_BACKEND");
    bool forceNull = env && strcmp(env, "null") == 0;
    ma_backend null = ma_backend_null;
    if (forceNull || !open_device(NULL, 0)) {
        if (!forceNull) fprintf(stderr, "[sound] no audio output device, using the null backend\n");
        if (!open_device(&null, 1)) return -1;
    }
    ma_engine_config ec = ma_engine_config_init();
    ec.pDevice = &g_dev;
    if (ma_engine_init(&ec, &g_eng) != MA_SUCCESS) {
        ma_device_uninit(&g_dev);
        ma_context_uninit(&g_ctx);
        return -1;
    }
    g_frames = 0;
    g_peak[0] = g_peak[1] = 0;
    if (ma_device_start(&g_dev) != MA_SUCCESS) {
        ma_engine_uninit(&g_eng);
        ma_device_uninit(&g_dev);
        ma_context_uninit(&g_ctx);
        return -1;
    }
    g_refs = 1;
    return 0;
}

extern "C" void ffsnd_shutdown(void) {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_refs == 0 || --g_refs > 0) return;
    ma_device_stop(&g_dev);
    ma_engine_uninit(&g_eng);
    ma_device_uninit(&g_dev);
    ma_context_uninit(&g_ctx);
}

extern "C" ffsnd_voice* ffsnd_voice_create_pcm(const void* pcm, uint32_t bytes, int bits, int channels, int rate) {
    ma_format fmt = bits == 8 ? ma_format_u8 : bits == 16 ? ma_format_s16 : bits == 24 ? ma_format_s24 : bits == 32 ? ma_format_s32 : ma_format_unknown;
    if (g_refs == 0 || fmt == ma_format_unknown || channels < 1 || rate <= 0) return NULL;
    ffsnd_voice* v = new ffsnd_voice;
    ma_uint64 frames = bytes / (ma_uint32)(bits / 8 * channels);
    if (ma_audio_buffer_ref_init(fmt, (ma_uint32)channels, pcm, frames, &v->ref) != MA_SUCCESS) { delete v; return NULL; }
    v->ref.sampleRate = (ma_uint32)rate;
    if (ma_sound_init_from_data_source(&g_eng, &v->ref, MA_SOUND_FLAG_NO_SPATIALIZATION, NULL, &v->sound) != MA_SUCCESS) {
        ma_audio_buffer_ref_uninit(&v->ref);
        delete v;
        return NULL;
    }
    return v;
}

extern "C" ffsnd_voice* ffsnd_voice_open_stream(const char* path) {
    if (g_refs == 0 || path == NULL) return NULL;
    std::string p(path);
    for (char& c : p) if (c == '\\') c = '/';
    ffsnd_voice* v = new ffsnd_voice;
    memset(&v->ref, 0, sizeof v->ref);
    if (ma_sound_init_from_file(&g_eng, p.c_str(), MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, NULL, NULL, &v->sound) != MA_SUCCESS) {
        delete v;
        return NULL;
    }
    return v;
}

extern "C" void ffsnd_voice_destroy(ffsnd_voice* v) {
    if (!v) return;
    ma_sound_uninit(&v->sound);
    if (v->ref.pData) ma_audio_buffer_ref_uninit(&v->ref);
    delete v;
}

extern "C" int ffsnd_voice_play(ffsnd_voice* v, int loop) {
    if (!v) return -1;
    ma_sound_set_looping(&v->sound, loop ? MA_TRUE : MA_FALSE);
    return ma_sound_start(&v->sound) == MA_SUCCESS ? 0 : -1;
}

extern "C" void ffsnd_voice_stop(ffsnd_voice* v) { if (v) ma_sound_stop(&v->sound); }
extern "C" void ffsnd_voice_rewind(ffsnd_voice* v) { if (v) ma_sound_seek_to_pcm_frame(&v->sound, 0); }
extern "C" int ffsnd_voice_playing(ffsnd_voice* v) {
    return v && ma_sound_is_playing(&v->sound) && !ma_sound_at_end(&v->sound);
}

static void apply_volume(ffsnd_voice* v) { ma_sound_set_volume(&v->sound, v->muted ? 0.0f : v->volume * v->att); }

extern "C" void ffsnd_voice_set_volume(ffsnd_voice* v, float linear) {
    if (!v) return;
    v->volume = linear;
    apply_volume(v);
}

// DirectSound 3D with DS3DALG_NO_VIRTUALIZATION (what the game requests) is plain stereo panning plus distance
// attenuation: "at 90 degrees to the left the sound comes only out of the left speaker; the vertical axis is
// ignored except for the distance" (DSBUFFERDESC docs). Done here directly instead of with miniaudio's HRTF-less
// spatializer, whose pan law differs (centre -6 dB per ear, far ear never below 0.2).
extern "C" void ffsnd_voice_set_3d(ffsnd_voice* v, const float* pos, float minDist, float maxDist) {
    if (!v) return;
    float pan = 0.0f, att = 1.0f;
    v->muted = false;
    if (pos) {
        float dist = sqrtf(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
        float horiz = sqrtf(pos[0] * pos[0] + pos[2] * pos[2]);
        if (dist > minDist) att = minDist / dist;  // inverse distance, rolloff factor 1
        v->muted = dist > maxDist;                 // DSBCAPS_MUTE3DATMAXDISTANCE
        // Left-handed, listener front (0,0,-1), top (0,1,0) => the listener's right ear points to -x.
        if (horiz > 0.0f) pan = -pos[0] / horiz;   // sine of the azimuth: -1 left .. +1 right
    }
    v->att = att;
    ma_sound_set_pan(&v->sound, pan);              // balance: centre = both ears full, far ear fades to 0
    apply_volume(v);
}

extern "C" uint64_t ffsnd_frames_mixed(void) { return g_frames.load(); }
extern "C" float ffsnd_take_peak(int channel) {
    uint32_t bits = g_peak[channel & 1].exchange(0);
    float f;
    memcpy(&f, &bits, 4);
    return f;
}
extern "C" uint32_t ffsnd_sample_rate(void) { return g_refs ? ma_engine_get_sample_rate(&g_eng) : 0; }
