#define COBJMACROS
#include <stdio.h>
#include <string.h>
#include "compat.h"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <SDL3/SDL.h>

#include "ns.h"
#include "ui.h"
#include "window.h"

enum { STATE_STOPPED, STATE_PLAYING, STATE_PAUSED };
enum { REASON_ENDED = 0, REASON_USER_EXITED = 2 };
#define TICK_S (1.0 / 120.0)

typedef struct { u32 isa, pad; id url; double start, end; u32 state, ticking, started; } Player;
#define PL(o) ((Player *)GP(o))

#define MAX_VC 4
static struct { id vc, player; } vcs[MAX_VC];

static struct {
    id player;
    IMFSourceReader *reader;
    DWORD video, audio;
    int has_audio, w, h, stride, eof, pending;
    LONGLONG pending_ts;
    u8 *frame;
    SDL_AudioStream *stream;
    Uint64 t0, paused_at;
} mv = {.video = MF_SOURCE_READER_INVALID_STREAM_INDEX, .audio = MF_SOURCE_READER_INVALID_STREAM_INDEX};

static int mf_ready;

static void media_close(void)
{
    if (mv.stream)
        SDL_DestroyAudioStream(mv.stream);
    if (mv.reader)
        IMFSourceReader_Release(mv.reader);
    free(mv.frame);
    if (mv.player)
        win_movie_end();
    memset(&mv, 0, sizeof mv);
    mv.video = mv.audio = MF_SOURCE_READER_INVALID_STREAM_INDEX;
}

static int host_movie_path(id url, WCHAR *out, int n)
{
    char host[MAX_PATH * 2];
    id path = url ? msg0(url, "path") : 0;
    const char *g = path ? ns_utf8(path) : NULL;
    if (!g || !rt_host_path(g, host, sizeof host))
        return 0;
    return MultiByteToWideChar(CP_UTF8, 0, host, -1, out, n) > 0;
}

static HRESULT set_type(GUID major, GUID sub, DWORD stream)
{
    IMFMediaType *t = NULL;
    HRESULT hr = MFCreateMediaType(&t);
    if (FAILED(hr))
        return hr;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &major);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &sub);
    if (IsEqualGUID(&major, &MFMediaType_Audio))
        IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    hr = IMFSourceReader_SetCurrentMediaType(mv.reader, stream, NULL, t);
    IMFMediaType_Release(t);
    return hr;
}

static int media_open(id url)
{
    WCHAR path[MAX_PATH * 2];
    IMFAttributes *attr = NULL;
    IMFMediaType *vt = NULL, *at = NULL;
    HRESULT hr = E_FAIL;
    if (!mf_ready) {
        HRESULT co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        if (FAILED(co) && co != RPC_E_CHANGED_MODE)
            rt_log("[movie] CoInitializeEx: 0x%08lx\n", (unsigned long)co);
        if (FAILED(hr = MFStartup(MF_VERSION, MFSTARTUP_LITE)))
            goto cleanup;
        mf_ready = 1;
    }
    if (!host_movie_path(url, path, MAX_PATH * 2)) {
        rt_log("[movie] no file for the movie URL\n");
        return 0;
    }
    if (FAILED(hr = MFCreateAttributes(&attr, 1)) ||
        FAILED(hr = IMFAttributes_SetUINT32(attr, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE)) ||
        FAILED(hr = MFCreateSourceReaderFromURL(path, attr, &mv.reader)))
        goto cleanup;
    for (DWORD i = 0;; i++) {
        IMFMediaType *t = NULL;
        GUID major;
        if (FAILED(IMFSourceReader_GetNativeMediaType(mv.reader, i, 0, &t)))
            break;
        if (SUCCEEDED(IMFMediaType_GetGUID(t, &MF_MT_MAJOR_TYPE, &major))) {
            if (IsEqualGUID(&major, &MFMediaType_Video) && mv.video == MF_SOURCE_READER_INVALID_STREAM_INDEX)
                mv.video = i;
            else if (IsEqualGUID(&major, &MFMediaType_Audio) && mv.audio == MF_SOURCE_READER_INVALID_STREAM_INDEX)
                mv.audio = i;
        }
        IMFMediaType_Release(t);
    }
    if (mv.video == MF_SOURCE_READER_INVALID_STREAM_INDEX) {
        hr = MF_E_INVALIDSTREAMNUMBER;
        goto cleanup;
    }
    IMFSourceReader_SetStreamSelection(mv.reader, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    IMFSourceReader_SetStreamSelection(mv.reader, mv.video, TRUE);
    if (FAILED(hr = set_type(MFMediaType_Video, MFVideoFormat_RGB32, mv.video)) ||
        FAILED(hr = IMFSourceReader_GetCurrentMediaType(mv.reader, mv.video, &vt)))
        goto cleanup;
    UINT64 size = 0;
    UINT32 stride = 0;
    IMFMediaType_GetUINT64(vt, &MF_MT_FRAME_SIZE, &size);
    mv.w = (int)(size >> 32), mv.h = (int)(UINT32)size;
    if (FAILED(IMFMediaType_GetUINT32(vt, &MF_MT_DEFAULT_STRIDE, &stride)))
        stride = (UINT32)mv.w * 4;
    mv.stride = (int)stride;
    if (mv.w <= 0 || mv.h <= 0 || mv.w > 4096 || mv.h > 4096 || abs(mv.stride) < mv.w * 4) {
        hr = MF_E_INVALIDMEDIATYPE;
        goto cleanup;
    }
    mv.frame = malloc((size_t)mv.w * (size_t)mv.h * 4);
    if (!mv.frame) {
        hr = E_OUTOFMEMORY;
        goto cleanup;
    }
    if (mv.audio != MF_SOURCE_READER_INVALID_STREAM_INDEX) {
        IMFSourceReader_SetStreamSelection(mv.reader, mv.audio, TRUE);
        UINT32 ch = 0, rate = 0;
        if (SUCCEEDED(set_type(MFMediaType_Audio, MFAudioFormat_PCM, mv.audio)) &&
            SUCCEEDED(IMFSourceReader_GetCurrentMediaType(mv.reader, mv.audio, &at)) &&
            SUCCEEDED(IMFMediaType_GetUINT32(at, &MF_MT_AUDIO_NUM_CHANNELS, &ch)) &&
            SUCCEEDED(IMFMediaType_GetUINT32(at, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) && ch && rate) {
            SDL_AudioSpec spec = {SDL_AUDIO_S16LE, (int)ch, (int)rate};
            mv.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
            if (!mv.stream)
                rt_log("[movie] audio stream: %s\n", SDL_GetError());
            mv.has_audio = mv.stream != NULL;
        }
        if (!mv.has_audio)
            IMFSourceReader_SetStreamSelection(mv.reader, mv.audio, FALSE);
    }
    rt_log("[movie] %dx%d video%s\n", mv.w, mv.h, mv.has_audio ? ", audio" : ", no audio");
    hr = S_OK;
cleanup:
    if (vt)
        IMFMediaType_Release(vt);
    if (at)
        IMFMediaType_Release(at);
    if (attr)
        IMFAttributes_Release(attr);
    if (FAILED(hr)) {
        rt_log("[movie] cannot play it: Media Foundation 0x%08lx\n", (unsigned long)hr);
        media_close();
        return 0;
    }
    return 1;
}

static void finish(int reason, const char *why)
{
    id p = mv.player;
    if (!p)
        return;
    objc_retain(p);
    PL(p)->state = STATE_STOPPED;
    PL(p)->started = 0;
    media_close();
    rt_log("[movie] finished (%s)\n", why);
    u32 mark = objc_pool_push();
    id info = ns_dict_new();
    ns_dict_set(info, ns_string("MPMoviePlayerPlaybackDidFinishReasonUserInfoKey"), ns_num_ll(reason));
    u32 a[] = {GA(ns_string("MPMoviePlayerPlaybackDidFinishNotification")), p, info};
    objc_msg(msg0(ns_class("NSNotificationCenter"), "defaultCenter"), "postNotificationName:object:userInfo:", 3, a);
    objc_pool_pop(mark);
    objc_release(p);
}

static void post_state(id p)
{
    u32 mark = objc_pool_push();
    ns_post_notification("MPMoviePlayerPlaybackStateDidChangeNotification", p);
    objc_pool_pop(mark);
}

static int read_sample(void)
{
    DWORD idx = 0, flags = 0;
    LONGLONG ts = 0;
    IMFSample *s = NULL;
    HRESULT hr = IMFSourceReader_ReadSample(mv.reader, (DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &idx, &flags, &ts, &s);
    if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
        rt_log("[movie] ReadSample: 0x%08lx\n", (unsigned long)hr);
        mv.eof = 1;
        return 0;
    }
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
        if (idx == mv.video)
            mv.eof = 1;
        if (mv.eof && mv.stream)
            SDL_FlushAudioStream(mv.stream);
        if (s)
            IMFSample_Release(s);
        return !mv.eof;
    }
    if (!s)
        return 1;
    IMFMediaBuffer *b = NULL;
    BYTE *p = NULL;
    DWORD len = 0;
    if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
        if (idx == mv.audio && mv.stream) {
            SDL_PutAudioStreamData(mv.stream, p, (int)len);
        } else if (idx == mv.video) {
            int row = mv.w * 4, st = abs(mv.stride);
            if ((DWORD)st * (DWORD)mv.h <= len) {
                for (int y = 0; y < mv.h; y++) {
                    int src = mv.stride > 0 ? y : mv.h - 1 - y;
                    memcpy(mv.frame + (size_t)y * (size_t)row, p + (size_t)src * (size_t)st, (size_t)row);
                }
                mv.pending = 1, mv.pending_ts = ts;
            }
        }
        IMFMediaBuffer_Unlock(b);
    }
    if (b)
        IMFMediaBuffer_Release(b);
    IMFSample_Release(s);
    return 1;
}

static void schedule(id p)
{
    if (!PL(p)->ticking) {
        PL(p)->ticking = 1;
        ns_perform_here(p, "_rtMovieTick", 0, TICK_S);
    }
}

static void pl_tick(CPU *c)
{
    id p = SELF;
    PL(p)->ticking = 0;
    if (mv.player != p || PL(p)->state != STATE_PLAYING)
        return;
    Uint64 now = SDL_GetTicksNS();
    LONGLONG elapsed = (LONGLONG)((now - mv.t0) / 100) + (LONGLONG)(PL(p)->start * 1e7);
    int shown = 0;
    while (!mv.eof || mv.pending) {
        if (mv.pending) {
            if (mv.pending_ts > elapsed)
                break;
            mv.pending = 0;
            shown = 1;
            continue;
        }
        if (!read_sample())
            break;
    }
    if (shown)
        win_movie_frame(mv.frame, mv.w, mv.h);
    int end_reached = PL(p)->end > PL(p)->start && elapsed >= (LONGLONG)(PL(p)->end * 1e7);
    if (end_reached || (mv.eof && !mv.pending && (!mv.stream || SDL_GetAudioStreamQueued(mv.stream) <= 0))) {
        finish(REASON_ENDED, "ended");
        return;
    }
    schedule(p);
}

static void start(id p)
{
    if (PL(p)->start > 0) {
        static const GUID time_100ns;
        PROPVARIANT pos;
        PropVariantInit(&pos);
        pos.vt = VT_I8;
        pos.hVal.QuadPart = (LONGLONG)(PL(p)->start * 1e7);
        IMFSourceReader_SetCurrentPosition(mv.reader, &time_100ns, &pos);
    }
    mv.t0 = SDL_GetTicksNS();
    if (mv.stream)
        SDL_ResumeAudioStreamDevice(mv.stream);
    PL(p)->started = 1;
    u32 mark = objc_pool_push();
    ns_post_notification("MPMoviePlayerLoadStateDidChangeNotification", p);
    objc_pool_pop(mark);
}

static void pl_play(CPU *c)
{
    id p = SELF;
    if (PL(p)->state == STATE_PLAYING)
        return;
    if (mv.player != p) {
        finish(REASON_ENDED, "replaced");
        if (!media_open(PL(p)->url))
            return;
        mv.player = p;
    }
    if (PL(p)->state == STATE_PAUSED) {
        mv.t0 += SDL_GetTicksNS() - mv.paused_at;
        if (mv.stream)
            SDL_ResumeAudioStreamDevice(mv.stream);
    } else if (!PL(p)->started) {
        start(p);
    }
    PL(p)->state = STATE_PLAYING;
    post_state(p);
    schedule(p);
}

static void pl_pause(CPU *c)
{
    id p = SELF;
    if (PL(p)->state != STATE_PLAYING || mv.player != p)
        return;
    PL(p)->state = STATE_PAUSED;
    mv.paused_at = SDL_GetTicksNS();
    if (mv.stream)
        SDL_PauseAudioStreamDevice(mv.stream);
    post_state(p);
}

static void pl_stop(CPU *c)
{
    if (mv.player == SELF)
        finish(REASON_USER_EXITED, "stopped");
    PL(SELF)->state = STATE_STOPPED;
}

static void pl_state(CPU *c) { ret_i(c, PL(SELF)->state); }
static void pl_setStart(CPU *c) { PL(SELF)->start = ARGD(0) > 0 ? ARGD(0) : 0; }
static void pl_setEnd(CPU *c) { PL(SELF)->end = ARGD(0); }
static void pl_ignore(CPU *c) { (void)c; }
static void pl_dealloc(CPU *c)
{
    if (mv.player == SELF)
        media_close();
    objc_release(PL(SELF)->url);
    objc_free_instance(SELF);
}

static void vc_initWithURL(CPU *c)
{
    id self = msg0(SELF, "init");
    if (!self) {
        ret_i(c, 0);
        return;
    }
    int slot = -1;
    for (int i = 0; i < MAX_VC; i++)
        if (!vcs[i].vc || vcs[i].vc == self) {
            slot = i;
            break;
        }
    if (slot < 0)
        slot = 0;
    id path = ARG(0) ? msg0(ARG(0), "path") : 0;
    rt_log("[movie] %s: %s\n", objc_class_name(rd32(self)), path ? ns_utf8(path) : "(no URL)");
    finish(REASON_ENDED, "replaced");
    if (!media_open(ARG(0))) {
        objc_release(self);
        ret_i(c, 0);
        return;
    }
    objc_release(vcs[slot].player);
    id p = ns_alloc(ns_class("MPMoviePlayerController"), sizeof(Player));
    PL(p)->url = objc_retain(ARG(0));
    PL(p)->end = -1;
    vcs[slot].vc = self, vcs[slot].player = p;
    mv.player = p;
    ns_perform_here(p, "play", 0, 0);
    ret_i(c, self);
}

static void vc_player(CPU *c)
{
    for (int i = 0; i < MAX_VC; i++)
        if (vcs[i].vc == SELF) {
            ret_i(c, vcs[i].player);
            return;
        }
    ret_i(c, 0);
}

int movie_event(const SDL_Event *e)
{
    if (!mv.player || !PL(mv.player)->started)
        return 0;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (!e->key.repeat && (e->key.scancode == SDL_SCANCODE_ESCAPE || e->key.scancode == SDL_SCANCODE_SPACE ||
                               e->key.scancode == SDL_SCANCODE_RETURN))
            finish(REASON_ENDED, "skipped");
        return 1;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        finish(REASON_ENDED, "skipped");
        return 1;
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return 1;
    }
    return 0;
}

void movie_init(void)
{
    static const NsMethod player[] = {
        {"play", pl_play, 0}, {"pause", pl_pause, 0}, {"stop", pl_stop, 0}, {"playbackState", pl_state, 0},
        {"setInitialPlaybackTime:", pl_setStart, 0}, {"setEndPlaybackTime:", pl_setEnd, 0},
        {"setControlStyle:", pl_ignore, 0}, {"setScalingMode:", pl_ignore, 0}, {"setFullscreen:", pl_ignore, 0},
        {"setUseApplicationAudioSession:", pl_ignore, 0}, {"_rtMovieTick", pl_tick, 0},
        {"dealloc", pl_dealloc, 0}, {NULL, NULL, 0}};
    ns_methods("MPMoviePlayerController", player);
    static const NsMethod vc[] = {
        {"initWithContentURL:", vc_initWithURL, 0}, {"moviePlayer", vc_player, 0}, {NULL, NULL, 0}};
    ns_methods("MPMoviePlayerViewController", vc);
}
