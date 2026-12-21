#include <stdio.h>
#include <string.h>
#include "compat.h"

#include <SDL3/SDL.h>

#include "ns.h"
#include "rt.h"

#define FOURCC(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))

#define CHUNK_FRAMES 1024
#define QUEUE_CHUNKS 3
#define MAX_RATE 48000
#define DEFAULT_RATE 44100

#define SESSION_CATEGORY FOURCC('a', 'c', 'a', 't')
#define SESSION_HW_RATE FOURCC('c', 'h', 's', 'r')
#define SESSION_HW_IO_DURATION FOURCC('c', 'h', 'b', 'd')
#define SESSION_ERR_PROPERTY FOURCC('p', 't', 'y', '?')
#define SESSION_ERR_SIZE FOURCC('!', 's', 'i', 'z')

#define UNIT_STREAM_FORMAT 8
#define UNIT_RENDER_CALLBACK 23
#define UNIT_ENABLE_IO 2003
#define SCOPE_INPUT 1
#define SCOPE_OUTPUT 2
#define FORMAT_LPCM FOURCC('l', 'p', 'c', 'm')
#define FORMAT_SIGNED_PACKED 0xC
#define ERR_INVALID_PROPERTY ((u32)-10879)
#define ERR_INVALID_PARAMETER ((u32)-10878)
#define ERR_FAILED_INIT ((u32)-10875)
#define ERR_FORMAT ((u32)-10868)
#define ERR_UNINITIALIZED ((u32)-10867)

#define TS_SIZE 64
#define TS_FLAGS 56
#define TS_SAMPLE_TIME_VALID 1
#define TS_RATE_SCALAR_VALID 4

static u32 component_cell, unit_cell;
static int unit_live, initialized;
static int rate, channels;
static u32 render_proc, render_ref;
static int hw;

static SRWLOCK lock = SRWLOCK_INIT;
static SDL_AudioStream *stream;
static int running;
static HANDLE pump, wake;

static void unimpl(const char *fmt, u32 a, u32 b)
{
    char what[96];
    snprintf(what, sizeof what, fmt, a, b);
    rt_unimpl(what, rt_cpu()->r[14]);
}

static int hw_rate(void)
{
    if (hw)
        return hw;
    SDL_AudioSpec spec;
    int frames;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) ||
        !SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &frames)) {
        rt_log("[audio] no playback device format (%s), reporting %d Hz\n", SDL_GetError(), DEFAULT_RATE);
        hw = DEFAULT_RATE;
    } else {
        hw = spec.freq > MAX_RATE ? MAX_RATE : spec.freq;
        rt_log("[audio] device %d Hz, %d ch, %d frames; hardware rate %d Hz\n", spec.freq, spec.channels, frames, hw);
    }
    return hw;
}

static DWORD WINAPI pump_main(void *p)
{
    (void)p;
    rt_thread_new(256 * 1024);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    u32 frame_bytes = (u32)channels * 2, bytes = CHUNK_FRAMES * frame_bytes;
    u32 target = QUEUE_CHUNKS * bytes;
    u8 *pcm = malloc(bytes);
    u32 *abl = malloc(16);
    u8 *ts = calloc(1, TS_SIZE);
    u32 *flags = malloc(4);
    if (!pcm || !abl || !ts || !flags)
        rt_fatal("out of memory (audio pump)");
    double sample_time = 0, one = 1.0;
    unsigned underruns = 0;
    int primed = 0;
    for (;;) {
        AcquireSRWLockExclusive(&lock);
        int queued = running && stream ? SDL_GetAudioStreamQueued(stream) : -1;
        u32 proc = render_proc, ref = render_ref;
        ReleaseSRWLockExclusive(&lock);
        if (queued < 0) {
            primed = 0;
            WaitForSingleObject(wake, INFINITE);
            continue;
        }
        if ((u32)queued >= target) {
            SDL_DelayNS(1000000);
            continue;
        }
        if (queued == 0 && primed && ++underruns <= 8)
            rt_log("[audio] underrun %u (stream drained)\n", underruns);
        memset(pcm, 0, bytes);
        abl[0] = 1;
        abl[1] = (u32)channels;
        abl[2] = bytes;
        abl[3] = GA(pcm);
        memcpy(ts, &sample_time, 8);
        memcpy(ts + 16, &one, 8);
        wr32(GA(ts + TS_FLAGS), TS_SAMPLE_TIME_VALID | TS_RATE_SCALAR_VALID);
        *flags = 0;
        u32 args[6] = {ref, GA(flags), GA(ts), 0, CHUNK_FRAMES, GA(abl)};
        rt_guest_call(rt_cpu(), proc, 6, args);
        music_mix((s16 *)pcm, CHUNK_FRAMES, channels, rate);
        sample_time += CHUNK_FRAMES;
        AcquireSRWLockExclusive(&lock);
        if (running && stream) {
            SDL_PutAudioStreamData(stream, pcm, (int)bytes);
            primed = 1;
        }
        ReleaseSRWLockExclusive(&lock);
    }
}

u32 h_AudioSessionInitialize(u32 runloop, u32 mode, u32 listener, u32 user)
{
    (void)runloop, (void)mode;
    rt_log("[audio] session init, interruption listener 0x%08x user 0x%08x\n", listener, user);
    hw_rate();
    return 0;
}

u32 h_AudioSessionSetActive(u32 on)
{
    (void)on;
    return 0;
}

u32 h_AudioSessionSetProperty(u32 id, u32 size, u32 data)
{
    if (id == SESSION_CATEGORY && size == 4) {
        rt_log("[audio] session category 0x%08x\n", rd32(data));
        return 0;
    }
    unimpl("AudioSessionSetProperty 0x%08x size %u", id, size);
    return SESSION_ERR_PROPERTY;
}

u32 h_AudioSessionGetProperty(u32 id, u32 size, u32 data)
{
    u32 n = rd32(size);
    if (id == SESSION_HW_RATE) {
        if (n != 8)
            return SESSION_ERR_SIZE;
        double r = hw_rate();
        memcpy(GP(data), &r, 8);
        return 0;
    }
    if (id == SESSION_HW_IO_DURATION) {
        if (n != 4)
            return SESSION_ERR_SIZE;
        float d = (float)CHUNK_FRAMES / (float)hw_rate();
        memcpy(GP(data), &d, 4);
        return 0;
    }
    unimpl("AudioSessionGetProperty 0x%08x size %u", id, n);
    return SESSION_ERR_PROPERTY;
}

u32 h_AudioComponentFindNext(u32 after, u32 desc)
{
    u32 type = rd32(desc), sub = rd32(desc + 4), maker = rd32(desc + 8);
    if (!after && type == FOURCC('a', 'u', 'o', 'u') && sub == FOURCC('r', 'i', 'o', 'c') &&
        maker == FOURCC('a', 'p', 'p', 'l'))
        return GA(&component_cell);
    unimpl("AudioComponentFindNext type 0x%08x subtype 0x%08x", type, sub);
    return 0;
}

u32 h_AudioComponentInstanceNew(u32 comp, u32 out)
{
    if (comp != GA(&component_cell) || unit_live) {
        unimpl("AudioComponentInstanceNew 0x%08x (live %u)", comp, (u32)unit_live);
        return ERR_INVALID_PARAMETER;
    }
    unit_live = 1;
    wr32(out, GA(&unit_cell));
    return 0;
}

static int is_unit(u32 unit) { return unit_live && unit == GA(&unit_cell); }

u32 h_AudioUnitSetProperty(u32 unit, u32 id, u32 scope, u32 elem, u32 data, u32 size)
{
    if (!is_unit(unit))
        return ERR_INVALID_PARAMETER;
    if (id == UNIT_ENABLE_IO && scope == SCOPE_OUTPUT && elem == 0 && size == 4 && rd32(data) == 1)
        return 0;
    if (id == UNIT_STREAM_FORMAT && scope == SCOPE_INPUT && elem == 0 && size >= 40) {
        double r;
        memcpy(&r, GP(data), 8);
        u32 fmt = rd32(data + 8), flags = rd32(data + 12), bpf = rd32(data + 24), ch = rd32(data + 28),
            bits = rd32(data + 32);
        if (fmt != FORMAT_LPCM || flags != FORMAT_SIGNED_PACKED || bits != 16 || (ch != 1 && ch != 2) ||
            bpf != ch * 2 || r < 8000 || r > 192000) {
            rt_log("[audio] stream format 0x%08x flags 0x%x %u bit %u ch %.0f Hz\n", fmt, flags, bits, ch, r);
            unimpl("AudioUnit stream format 0x%08x flags 0x%x", fmt, flags);
            return ERR_FORMAT;
        }
        rate = (int)r;
        channels = (int)ch;
        return 0;
    }
    if (id == UNIT_RENDER_CALLBACK && elem == 0 && size == 8) {
        AcquireSRWLockExclusive(&lock);
        render_proc = rd32(data);
        render_ref = rd32(data + 4);
        ReleaseSRWLockExclusive(&lock);
        return 0;
    }
    unimpl("AudioUnitSetProperty %u scope %u", id, scope);
    return ERR_INVALID_PROPERTY;
}

u32 h_AudioUnitInitialize(u32 unit)
{
    if (!is_unit(unit))
        return ERR_INVALID_PARAMETER;
    if (initialized)
        return 0;
    if (!render_proc || !rate) {
        rt_log("[audio] AudioUnitInitialize before a stream format and render callback\n");
        return ERR_FAILED_INIT;
    }
    SDL_AudioSpec spec = {SDL_AUDIO_S16LE, channels, rate};
    SDL_AudioStream *s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!s) {
        rt_log("[audio] SDL_OpenAudioDeviceStream: %s\n", SDL_GetError());
        return ERR_FAILED_INIT;
    }
    AcquireSRWLockExclusive(&lock);
    stream = s;
    ReleaseSRWLockExclusive(&lock);
    initialized = 1;
    rt_log("[audio] RemoteIO %d Hz, %d ch, s16, render 0x%08x ref 0x%08x\n", rate, channels, render_proc, render_ref);
    return 0;
}

u32 h_AudioUnitUninitialize(u32 unit)
{
    if (!is_unit(unit))
        return ERR_INVALID_PARAMETER;
    AcquireSRWLockExclusive(&lock);
    SDL_AudioStream *s = stream;
    stream = NULL;
    running = 0;
    ReleaseSRWLockExclusive(&lock);
    if (s)
        SDL_DestroyAudioStream(s);
    initialized = 0;
    return 0;
}

u32 h_AudioOutputUnitStart(u32 unit)
{
    if (!is_unit(unit))
        return ERR_INVALID_PARAMETER;
    if (!initialized)
        return ERR_UNINITIALIZED;
    if (!pump) {
        wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        pump = wake ? CreateThread(NULL, 16u << 20, pump_main, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL) : NULL;
        if (!pump) {
            rt_log("[audio] cannot start the render thread (%lu)\n", GetLastError());
            if (wake)
                CloseHandle(wake);
            wake = NULL;
            return ERR_FAILED_INIT;
        }
    }
    AcquireSRWLockExclusive(&lock);
    running = 1;
    SDL_ResumeAudioStreamDevice(stream);
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
    return 0;
}

u32 h_AudioOutputUnitStop(u32 unit)
{
    if (!is_unit(unit))
        return ERR_INVALID_PARAMETER;
    AcquireSRWLockExclusive(&lock);
    running = 0;
    if (stream) {
        SDL_PauseAudioStreamDevice(stream);
        SDL_ClearAudioStream(stream);
    }
    ReleaseSRWLockExclusive(&lock);
    return 0;
}

void audio_silence(void)
{
    SDL_AudioStream *s = stream;
    if (s)
        SDL_PauseAudioStreamDevice(s);
}

u32 h_AudioComponentInstanceDispose(u32 unit)
{
    if (!is_unit(unit))
        return ERR_INVALID_PARAMETER;
    h_AudioUnitUninitialize(unit);
    AcquireSRWLockExclusive(&lock);
    render_proc = render_ref = 0;
    ReleaseSRWLockExclusive(&lock);
    rate = channels = 0;
    unit_live = 0;
    return 0;
}
