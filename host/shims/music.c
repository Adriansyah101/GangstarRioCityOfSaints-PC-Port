#define COBJMACROS
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include "ns.h"
#include "ns_internal.h"
#include "ui.h"

#define MAX_SONGS 4096
#define MAX_LISTS 64
#define NAME_MAX_BYTES 64
#define RING_FRAMES 48000
#define RAMP_PER_FRAME (1.0f / 2048.0f)
#define READ_WAIT_MS 15
#define ROOT_LIST "Custom Playlist"

enum { STOPPED, PLAYING, PAUSED };
enum { REPEAT_DEFAULT, REPEAT_NONE, REPEAT_ONE, REPEAT_ALL };
enum { QUERY_PLAYLISTS, QUERY_SONGS };

typedef struct { char name[NAME_MAX_BYTES]; int first, count; } List;
typedef struct { u32 isa, kind; } Query;
typedef struct { u32 isa, list; } Playlist;

static WCHAR *songs[MAX_SONGS];
static int nsongs;
static List lists[MAX_LISTS];
static int nlists, scanned;

static SRWLOCK lock = SRWLOCK_INIT;
static int state = STOPPED, repeat = REPEAT_DEFAULT, shuffle;
static int queue[MAX_SONGS], nqueue, pos, gen, notify_song, notify_state;
static id player;

static s16 ring[RING_FRAMES * 2];
static int ring_head, ring_fill, out_rate, ring_gen;
static float volume = 1.0f, gain;
static HANDLE wake;
static int thread_started;

static int song_kind(const WCHAR *name)
{
    const WCHAR *dot = wcsrchr(name, L'.');
    return dot && (!_wcsicmp(dot, L".mp3") || !_wcsicmp(dot, L".ogg") || !_wcsicmp(dot, L".wav") ||
                   !_wcsicmp(dot, L".flac"));
}

static int cmp_song(const void *a, const void *b) { return _wcsicmp(*(WCHAR *const *)a, *(WCHAR *const *)b); }

static void walk(const WCHAR *dir, int depth)
{
    WCHAR pat[MAX_PATH * 2];
    if (_snwprintf(pat, MAX_PATH * 2, L"%ls\\*", dir) < 0)
        return;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (fd.cFileName[0] == L'.' || nsongs >= MAX_SONGS)
            continue;
        WCHAR full[MAX_PATH * 2];
        if (_snwprintf(full, MAX_PATH * 2, L"%ls\\%ls", dir, fd.cFileName) < 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth > 0)
                walk(full, depth + 1);
        } else if (song_kind(fd.cFileName) && (songs[nsongs] = _wcsdup(full)) != NULL) {
            nsongs++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void add_list(const char *name, int first)
{
    if (nsongs == first || nlists >= MAX_LISTS)
        return;
    qsort(songs + first, (size_t)(nsongs - first), sizeof *songs, cmp_song);
    snprintf(lists[nlists].name, NAME_MAX_BYTES, "%s", name);
    lists[nlists].first = first, lists[nlists].count = nsongs - first;
    rt_log("[music] playlist \"%s\": %d songs\n", name, nsongs - first);
    nlists++;
}

static int cmp_dir(const void *a, const void *b) { return _wcsicmp((const WCHAR *)a, (const WCHAR *)b); }

static void scan(void)
{
    if (scanned)
        return;
    scanned = 1;
    char dir8[MAX_PATH * 2];
    WCHAR dir[MAX_PATH * 2];
    snprintf(dir8, sizeof dir8, "%s" RT_SEP "music", rt_home_dir());
    if (!MultiByteToWideChar(CP_UTF8, 0, dir8, -1, dir, MAX_PATH * 2))
        return;
    if (CreateDirectoryW(dir, NULL))
        rt_log("[music] made the empty music folder\n");
    walk(dir, 0);
    add_list(ROOT_LIST, 0);
    static WCHAR subs[MAX_LISTS][MAX_PATH];
    int nsubs = 0;
    WCHAR pat[MAX_PATH * 2];
    WIN32_FIND_DATAW fd;
    _snwprintf(pat, MAX_PATH * 2, L"%ls\\*", dir);
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.' && nsubs < MAX_LISTS)
                wcsncpy(subs[nsubs++], fd.cFileName, MAX_PATH - 1);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    qsort(subs, (size_t)nsubs, sizeof subs[0], cmp_dir);
    for (int i = 0; i < nsubs; i++) {
        WCHAR full[MAX_PATH * 2];
        char name[NAME_MAX_BYTES];
        int first = nsongs;
        _snwprintf(full, MAX_PATH * 2, L"%ls\\%ls", dir, subs[i]);
        walk(full, 1);
        if (!WideCharToMultiByte(CP_UTF8, 0, subs[i], -1, name, sizeof name, NULL, NULL))
            snprintf(name, sizeof name, "Playlist %d", i + 1);
        add_list(name, first);
    }
    rt_log("[music] %d songs in %d playlists\n", nsongs, nlists);
}

static void ring_flush(void)
{
    ring_head = ring_fill = 0;
    ring_gen++;
}

static u32 shuffle_state;

static u32 shuffle_next(void)
{
    if (!shuffle_state)
        shuffle_state = (u32)GetTickCount64() | 1u;
    shuffle_state ^= shuffle_state << 13;
    shuffle_state ^= shuffle_state >> 17;
    shuffle_state ^= shuffle_state << 5;
    return shuffle_state;
}

static void set_queue(int first, int count)
{
    AcquireSRWLockExclusive(&lock);
    nqueue = count < MAX_SONGS ? count : MAX_SONGS;
    for (int i = 0; i < nqueue; i++)
        queue[i] = first + i;
    for (int i = nqueue - 1; shuffle && i > 0; i--) {
        int j = (int)(shuffle_next() % (u32)(i + 1)), t = queue[i];
        queue[i] = queue[j], queue[j] = t;
    }
    pos = 0, gen++;
    ring_flush();
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
}

static void to_stereo_float(const s16 *in, int frames, int ch, float *out)
{
    for (int i = 0; i < frames; i++) {
        out[2 * i] = in[i * ch];
        out[2 * i + 1] = in[i * ch + (ch > 1)];
    }
}

typedef struct { double phase; float last[2]; } Resampler;

static int ring_push(const float *in, int frames, int in_rate, Resampler *rs, int my_gen)
{
    double step = (double)in_rate / (double)out_rate;
    int k = 0;
    while (rs->phase <= frames - 1) {
        AcquireSRWLockExclusive(&lock);
        int stale = my_gen != ring_gen || state == STOPPED;
        int room = state == PLAYING ? RING_FRAMES - ring_fill : 0;
        if (stale || !room) {
            ReleaseSRWLockExclusive(&lock);
            if (stale)
                return 0;
            WaitForSingleObject(wake, READ_WAIT_MS);
            continue;
        }
        for (; room > 0 && rs->phase <= frames - 1; room--, k++) {
            int i0 = (int)floor(rs->phase);
            float f = (float)(rs->phase - i0);
            const float *a = i0 < 0 ? rs->last : in + 2 * i0, *b = in + 2 * (i0 + 1);
            int at = (ring_head + ring_fill) % RING_FRAMES;
            for (int c = 0; c < 2; c++) {
                float v = a[c] + (b[c] - a[c]) * f;
                ring[2 * at + c] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            ring_fill++;
            rs->phase += step;
        }
        ReleaseSRWLockExclusive(&lock);
    }
    rs->phase -= frames;
    rs->last[0] = in[2 * (frames - 1)], rs->last[1] = in[2 * (frames - 1) + 1];
    return 1;
}

static IMFSourceReader *open_song(const WCHAR *path, int *rate, int *ch)
{
    IMFSourceReader *r = NULL;
    IMFMediaType *t = NULL, *cur = NULL;
    UINT32 c = 0, hz = 0;
    HRESULT hr = MFCreateSourceReaderFromURL(path, NULL, &r);
    if (FAILED(hr))
        goto cleanup;
    IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    if (FAILED(hr = MFCreateMediaType(&t)))
        goto cleanup;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    if (FAILED(hr = IMFSourceReader_SetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, t)) ||
        FAILED(hr = IMFSourceReader_GetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur)) ||
        FAILED(hr = IMFMediaType_GetUINT32(cur, &MF_MT_AUDIO_NUM_CHANNELS, &c)) ||
        FAILED(hr = IMFMediaType_GetUINT32(cur, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz)))
        goto cleanup;
    if (!c || !hz)
        hr = MF_E_INVALIDMEDIATYPE;
cleanup:
    if (t)
        IMFMediaType_Release(t);
    if (cur)
        IMFMediaType_Release(cur);
    if (FAILED(hr)) {
        rt_log("[music] cannot decode %ls: Media Foundation 0x%08lx\n", wcsrchr(path, L'\\') + 1, (unsigned long)hr);
        if (r)
            IMFSourceReader_Release(r);
        return NULL;
    }
    *rate = (int)hz, *ch = (int)c;
    return r;
}

static int advance(int by)
{
    if (!nqueue)
        return 0;
    if (repeat == REPEAT_ONE && by > 0)
        return 1;
    pos += by;
    if (pos >= nqueue || pos < 0) {
        if (repeat == REPEAT_NONE) {
            pos = 0;
            return 0;
        }
        pos = (pos + nqueue) % nqueue;
    }
    return 1;
}

static int play_one(int song, int my_gen)
{
    int rate = 0, ch = 0, fed = 0;
    IMFSourceReader *r = open_song(songs[song], &rate, &ch);
    if (!r)
        return -1;
    rt_log("[music] playing %ls (%d Hz, %d ch)\n", wcsrchr(songs[song], L'\\') + 1, rate, ch);
    Resampler rs = {0, {0, 0}};
    float *tmp = NULL;
    size_t tmp_frames = 0;
    for (;;) {
        DWORD flags = 0;
        IMFSample *sample = NULL;
        HRESULT hr = IMFSourceReader_ReadSample(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL,
                                                &sample);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            if (sample)
                IMFSample_Release(sample);
            break;
        }
        if (!sample)
            continue;
        IMFMediaBuffer *buf = NULL;
        BYTE *bytes = NULL;
        DWORD len = 0;
        int ok = 1;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(sample, &buf)) &&
            SUCCEEDED(IMFMediaBuffer_Lock(buf, &bytes, NULL, &len))) {
            int frames = (int)(len / (2u * (DWORD)ch));
            if (frames > 0 && (size_t)frames > tmp_frames) {
                float *p = realloc(tmp, (size_t)frames * 2 * sizeof *tmp);
                if (p)
                    tmp = p, tmp_frames = (size_t)frames;
            }
            if (frames > 0 && (size_t)frames <= tmp_frames) {
                to_stereo_float((const s16 *)bytes, frames, ch, tmp);
                ok = ring_push(tmp, frames, rate, &rs, my_gen);
                fed = 1;
            }
            IMFMediaBuffer_Unlock(buf);
        }
        if (buf)
            IMFMediaBuffer_Release(buf);
        IMFSample_Release(sample);
        if (!ok)
            break;
    }
    free(tmp);
    IMFSourceReader_Release(r);
    return fed;
}

static DWORD WINAPI decoder_main(void *p)
{
    (void)p;
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(co) && co != RPC_E_CHANGED_MODE)
        rt_log("[music] CoInitializeEx: 0x%08lx\n", (unsigned long)co);
    if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {
        rt_log("[music] Media Foundation did not start; the music folder stays silent\n");
        return 0;
    }
    int failures = 0;
    for (;;) {
        AcquireSRWLockExclusive(&lock);
        int go = state == PLAYING && nqueue && out_rate, my_gen = ring_gen, song = go ? queue[pos] : -1;
        ReleaseSRWLockExclusive(&lock);
        if (!go) {
            WaitForSingleObject(wake, INFINITE);
            continue;
        }
        int r = play_one(song, my_gen);
        AcquireSRWLockExclusive(&lock);
        if (my_gen == ring_gen && state == PLAYING) {
            failures = r < 0 ? failures + 1 : 0;
            if (failures >= nqueue || !advance(1)) {
                state = STOPPED;
                notify_state = 1;
                failures = 0;
            }
            notify_song = 1;
        }
        int note = notify_song || notify_state;
        ReleaseSRWLockExclusive(&lock);
        if (note && player)
            ns_perform_main(player, "_rtMusicNotify", 0);
    }
}

void music_set_shuffle(int on) { shuffle = on != 0; }

static void start_thread(void)
{
    if (thread_started)
        return;
    thread_started = 1;
    wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE t = wake ? CreateThread(NULL, 0, decoder_main, NULL, 0, NULL) : NULL;
    if (t)
        CloseHandle(t);
    else
        rt_log("[music] cannot start the decoder thread (%lu)\n", GetLastError());
}

void music_mix(s16 *pcm, int frames, int channels, int rate)
{
    if (!thread_started || channels < 1)
        return;
    AcquireSRWLockExclusive(&lock);
    if (out_rate != rate) {
        out_rate = rate;
        ring_flush();
        SetEvent(wake);
    }
    float want = state == PLAYING ? volume : 0.0f;
    int n = state == PLAYING ? (ring_fill < frames ? ring_fill : frames) : 0;
    for (int i = 0; i < frames; i++) {
        gain += gain < want ? fminf(RAMP_PER_FRAME, want - gain) : -fminf(RAMP_PER_FRAME, gain - want);
        if (i >= n)
            continue;
        const s16 *s = ring + 2 * ((ring_head + i) % RING_FRAMES);
        for (int c = 0; c < channels; c++) {
            int v = pcm[i * channels + c] + (int)lrintf(s[c < 2 ? c : 1] * gain);
            pcm[i * channels + c] = (s16)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    ring_head = (ring_head + n) % RING_FRAMES;
    ring_fill -= n;
    ReleaseSRWLockExclusive(&lock);
    if (n)
        SetEvent(wake);
}

void music_set_volume(float v) { volume = v < 0 ? 0 : v > 1 ? 1 : v; }

static void set_state(int s)
{
    AcquireSRWLockExclusive(&lock);
    if (s == STOPPED && state != STOPPED) {
        ring_flush();
        pos = 0;
    }
    int changed = state != s;
    state = s;
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
    if (changed)
        ns_post_notification("MPMusicPlayerControllerPlaybackStateDidChangeNotification", player);
}

static void mp_shared(CPU *c)
{
    scan();
    start_thread();
    if (!player)
        player = objc_retain(ns_alloc(ns_class("MPMusicPlayerController"), 8));
    ret_i(c, player);
}

static void mp_play(CPU *c)
{
    (void)c;
    if (!nqueue)
        set_queue(0, nsongs);
    rt_log("[music] play (%d songs queued)\n", nqueue);
    set_state(nqueue ? PLAYING : STOPPED);
}

static void mp_pause(CPU *c)
{
    (void)c;
    rt_log("[music] pause\n");
    if (state == PLAYING)
        set_state(PAUSED);
}

static void mp_stop(CPU *c)
{
    (void)c;
    rt_log("[music] stop\n");
    set_state(STOPPED);
}

static void mp_next(CPU *c)
{
    (void)c;
    AcquireSRWLockExclusive(&lock);
    int saved = repeat;
    if (repeat == REPEAT_ONE)
        repeat = REPEAT_ALL;
    advance(1);
    repeat = saved;
    ring_flush();
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
    ns_post_notification("MPMusicPlayerControllerNowPlayingItemDidChangeNotification", player);
}

static void mp_previous(CPU *c)
{
    (void)c;
    AcquireSRWLockExclusive(&lock);
    if (nqueue)
        pos = (pos + nqueue - 1) % nqueue;
    ring_flush();
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
    ns_post_notification("MPMusicPlayerControllerNowPlayingItemDidChangeNotification", player);
}

static void mp_state(CPU *c) { ret_i(c, (u32)state); }
static void mp_set_repeat(CPU *c) { repeat = (int)ARG(0) <= REPEAT_ALL ? (int)ARG(0) : REPEAT_DEFAULT; }
static void mp_repeat(CPU *c) { ret_i(c, (u32)repeat); }
static void mp_set_shuffle(CPU *c) { shuffle = ARG(0) != 1; }
static void mp_ignore(CPU *c) { (void)c; }

static void mp_queue_collection(CPU *c)
{
    id coll = ARG(0);
    int i = coll && objc_is_kind(coll, ns_class("MPMediaPlaylist")) ? (int)((Playlist *)GP(coll))->list : -1;
    if (i >= 0 && i < nlists) {
        rt_log("[music] queue \"%s\"\n", lists[i].name);
        set_queue(lists[i].first, lists[i].count);
    } else {
        set_queue(0, nsongs);
    }
}

static void mp_queue_query(CPU *c)
{
    (void)c;
    rt_log("[music] queue all %d songs\n", nsongs);
    set_queue(0, nsongs);
}

static void mp_notify(CPU *c)
{
    (void)c;
    AcquireSRWLockExclusive(&lock);
    int song = notify_song, st = notify_state;
    notify_song = notify_state = 0;
    ReleaseSRWLockExclusive(&lock);
    if (song)
        ns_post_notification("MPMusicPlayerControllerNowPlayingItemDidChangeNotification", player);
    if (st)
        ns_post_notification("MPMusicPlayerControllerPlaybackStateDidChangeNotification", player);
}

static id query_new(u32 kind)
{
    scan();
    id q = ns_alloc(ns_class("MPMediaQuery"), sizeof(Query));
    ((Query *)GP(q))->kind = kind;
    return objc_autorelease(q);
}

static void q_playlists(CPU *c) { ret_i(c, query_new(QUERY_PLAYLISTS)); }
static void q_songs(CPU *c) { ret_i(c, query_new(QUERY_SONGS)); }

static void q_collections(CPU *c)
{
    id arr = ns_array_new(NULL, 0);
    for (int i = 0; ((Query *)GP(SELF))->kind == QUERY_PLAYLISTS && i < nlists; i++) {
        id p = ns_alloc(ns_class("MPMediaPlaylist"), sizeof(Playlist));
        ((Playlist *)GP(p))->list = (u32)i;
        ns_array_add(arr, p);
        objc_release(p);
    }
    ret_i(c, objc_autorelease(arr));
}

static void pl_value(CPU *c)
{
    u32 i = ((Playlist *)GP(SELF))->list;
    const char *key = ARG(0) ? ns_utf8(ARG(0)) : "";
    ret_i(c, i < (u32)nlists && strstr(key, "Name") ? ns_string(lists[i].name) : 0);
}

static void pl_count(CPU *c)
{
    u32 i = ((Playlist *)GP(SELF))->list;
    ret_i(c, i < (u32)nlists ? (u32)lists[i].count : 0);
}

static void lib_shared(CPU *c)
{
    static id lib;
    if (!lib)
        lib = objc_retain(ns_alloc(ns_class("MPMediaLibrary"), 4));
    ret_i(c, lib);
}

void music_init(void)
{
    static const NsMethod mp[] = {
        {"iPodMusicPlayer", mp_shared, 1}, {"applicationMusicPlayer", mp_shared, 1}, {"play", mp_play, 0},
        {"pause", mp_pause, 0}, {"stop", mp_stop, 0}, {"skipToNextItem", mp_next, 0},
        {"skipToPreviousItem", mp_previous, 0}, {"playbackState", mp_state, 0}, {"setRepeatMode:", mp_set_repeat, 0},
        {"repeatMode", mp_repeat, 0}, {"setShuffleMode:", mp_set_shuffle, 0},
        {"setQueueWithItemCollection:", mp_queue_collection, 0}, {"setQueueWithQuery:", mp_queue_query, 0},
        {"beginGeneratingPlaybackNotifications", mp_ignore, 0}, {"endGeneratingPlaybackNotifications", mp_ignore, 0},
        {"_rtMusicNotify", mp_notify, 0}, {NULL, NULL, 0}};
    ns_methods("MPMusicPlayerController", mp);
    static const NsMethod q[] = {
        {"playlistsQuery", q_playlists, 1}, {"songsQuery", q_songs, 1}, {"collections", q_collections, 0},
        {NULL, NULL, 0}};
    ns_methods("MPMediaQuery", q);
    static const NsMethod pl[] = {{"valueForProperty:", pl_value, 0}, {"count", pl_count, 0}, {NULL, NULL, 0}};
    ns_methods("MPMediaPlaylist", pl);
    ns_methods("MPMediaItemCollection", pl);
    static const NsMethod lib[] = {
        {"defaultMediaLibrary", lib_shared, 1}, {"beginGeneratingLibraryChangeNotifications", mp_ignore, 0},
        {"endGeneratingLibraryChangeNotifications", mp_ignore, 0}, {NULL, NULL, 0}};
    ns_methods("MPMediaLibrary", lib);
}
