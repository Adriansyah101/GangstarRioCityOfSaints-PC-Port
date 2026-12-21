#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "compat.h"

#include <dwmapi.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include "eagl.h"
#include "game_hooks.h"
#include "ns.h"
#include "ui.h"
#include "window.h"

#define FULL_RATE 0.98f
#define OVER_RATE 1.02f
#define SPIN_NS 1000000ull
#define RATE_NEAR 0.1f
#define RATE_EXACT 0.01f
#define RATE_LOG 0.005f
#define HZ_CHECK_NS 500000000ull

typedef void(APIENTRY *PfnGenFramebuffers)(GLsizei, GLuint *);
typedef void(APIENTRY *PfnBindFramebuffer)(GLenum, GLuint);
typedef void(APIENTRY *PfnFramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
typedef void(APIENTRY *PfnFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void(APIENTRY *PfnBlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield,
                                           GLenum);
static PfnGenFramebuffers gen_fb;
static PfnBindFramebuffer bind_fb;
static PfnFramebufferRenderbuffer fb_rb;
static PfnFramebufferTexture2D fb_tex;
static PfnBlitFramebuffer blit;

static SDL_GLContext present_gl;
static GLuint src_fbo, dst_fbo, tex, movie_tex;
static int tex_w, tex_h, movie_on;
static int vsync = 1, fps_cap, exclusive, full_on, stale, throttle, background_fps, minimized_fps, swap_set = -1;
static int interval = -1;
static float vsync_backstop;
static Uint64 hz_checked;
static int desk_w = 1920, desk_h = 1080, mode_on, win_w, win_h, full_w, full_h;
static u32 shown;
static SDL_DisplayMode full_mode;
static Uint64 next_frame_ns;

static const char *shot_dir;
static Uint64 shot_every_ms, shot_next;
static unsigned shot_n;
static SDL_AtomicInt shot_wanted;

typedef struct {
    SDL_Surface *pixels;
    char path[MAX_PATH * 2], name[64];
} PngJob;

static void screen_for(int w, int h, int four_three)
{
    float aspect = four_three ? 4.0f / 3.0f : (float)w / (float)h;
    if (aspect < 4.0f / 3.0f)
        aspect = 4.0f / 3.0f;
    ui_screen_h = UI_SCREEN_W * aspect;
    ui_scale = fminf((float)h / UI_SCREEN_W, (float)w / ui_screen_h);
}

static SDL_Surface *icon_at(HINSTANCE inst, int n)
{
    SDL_Surface *s = NULL;
    HDC dc = NULL;
    ICONINFO ii = {0};
    HICON h = (HICON)LoadImageW(inst, L"IDI_ICON1", IMAGE_ICON, n, n, LR_DEFAULTCOLOR);
    if (!h || !GetIconInfo(h, &ii))
        goto cleanup;
    s = SDL_CreateSurface(n, n, SDL_PIXELFORMAT_ARGB8888);
    dc = GetDC(NULL);
    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = n;
    bi.bmiHeader.biHeight = -n;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    if (!s || !dc || s->pitch != n * 4 || GetDIBits(dc, ii.hbmColor, 0, (UINT)n, s->pixels, &bi, DIB_RGB_COLORS) != n) {
        SDL_DestroySurface(s);
        s = NULL;
    }
cleanup:
    if (dc)
        ReleaseDC(NULL, dc);
    if (ii.hbmColor)
        DeleteObject(ii.hbmColor);
    if (ii.hbmMask)
        DeleteObject(ii.hbmMask);
    if (h)
        DestroyIcon(h);
    return s;
}

static void set_icon(void)
{
    static const int alt[] = {64, 48, 32, 24, 16};
    HINSTANCE inst = GetModuleHandleW(NULL);
    SDL_Surface *big = icon_at(inst, 256);
    if (!big) {
        rt_log("[window] no 256 x 256 IDI_ICON1 in the exe; the window keeps the class icon\n");
        return;
    }
    for (size_t i = 0; i < sizeof alt / sizeof *alt; i++) {
        SDL_Surface *s = icon_at(inst, alt[i]);
        if (s) {
            SDL_AddSurfaceAlternateImage(big, s);
            SDL_DestroySurface(s);
        }
    }
    if (!SDL_SetWindowIcon(ui_window, big))
        rt_log("[window] SDL_SetWindowIcon: %s\n", SDL_GetError());
    SDL_DestroySurface(big);
}

static void read_rates(void)
{
    fps_cap = rt_config_int("FPS_CAP");
    vsync = rt_config_int("VSYNC") != 0;
    throttle = rt_config_int("BACKGROUND_THROTTLE") != 0;
    background_fps = rt_config_int("BACKGROUND_FPS");
    minimized_fps = rt_config_int("MINIMIZED_FPS");
    interval = -1;
}

float win_refresh_hz(void)
{
    DWM_TIMING_INFO ti;
    memset(&ti, 0, sizeof ti);
    ti.cbSize = sizeof ti;
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(ui_window));
    float mode = m ? m->refresh_rate : 0;
    if (!(exclusive && full_on) && SUCCEEDED(DwmGetCompositionTimingInfo(NULL, &ti)) && ti.rateRefresh.uiDenominator &&
        ti.rateRefresh.uiNumerator) {
        float dwm = (float)ti.rateRefresh.uiNumerator / (float)ti.rateRefresh.uiDenominator;
        float off = fabsf(dwm - mode);
        if (mode <= 0 || off <= mode * RATE_EXACT || off > mode * RATE_NEAR)
            return dwm;
    }
    return mode;
}

static void pick_interval(void)
{
    float hz = vsync ? win_refresh_hz() : 0, cap = (float)fps_cap, backstop = 0;
    if (vsync && fps_cap > 0 && (hz <= 0 || cap < hz * FULL_RATE || cap > hz * OVER_RATE))
        backstop = cap;
    int moved = vsync != interval || fabsf(backstop - vsync_backstop) > vsync_backstop * RATE_LOG;
    interval = vsync;
    vsync_backstop = backstop;
    if (vsync && moved)
        rt_log("[window] vsync: %.2f Hz display, every refresh, %s %.1f fps (FPS_CAP %d)\n", hz,
               backstop > 0 ? "paced to" : "no pacer,", backstop > 0 ? backstop : hz, fps_cap);
}

static void window_size(int *ww, int *wh)
{
    *ww = rt_config_int("WINDOW_WIDTH"), *wh = rt_config_int("WINDOW_HEIGHT");
    if (*ww <= 0 || *wh <= 0)
        *wh = desk_h * 3 / 4, *ww = *wh * desk_w / desk_h;
}

static int pick_full_mode(int fw, int fh)
{
    if (fw <= 0 || fh <= 0)
        fw = desk_w, fh = desk_h;
    if (SDL_GetClosestFullscreenDisplayMode(SDL_GetPrimaryDisplay(), fw, fh, 0.0f, true, &full_mode))
        return 1;
    rt_log("[window] no full-screen mode near %dx%d: %s\n", fw, fh, SDL_GetError());
    return 0;
}

static void focus_loss_policy(void)
{
    int switches = exclusive && (full_mode.w != desk_w || full_mode.h != desk_h);
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, switches ? "1" : "0");
}

static int copy_twin(HDC dc, const PIXELFORMATDESCRIPTOR *want)
{
    const DWORD need = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER | PFD_SWAP_COPY;
    int n = DescribePixelFormat(dc, 1, sizeof(PIXELFORMATDESCRIPTOR), NULL);
    for (int i = 1; i <= n; i++) {
        PIXELFORMATDESCRIPTOR c;
        memset(&c, 0, sizeof c);
        if (!DescribePixelFormat(dc, i, sizeof c, &c))
            continue;
        if ((c.dwFlags & need) == need && !(c.dwFlags & PFD_GENERIC_FORMAT) && c.iPixelType == want->iPixelType &&
            c.cColorBits == want->cColorBits && c.cAlphaBits == want->cAlphaBits &&
            c.cDepthBits == want->cDepthBits && c.cStencilBits == want->cStencilBits &&
            c.cAccumBits == want->cAccumBits)
            return i;
    }
    return 0;
}

static HWND format_window(void)
{
    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = RT_GAME_NAME "Format";
    wc.style = CS_OWNDC;
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowExA(0, wc.lpszClassName, "", WS_POPUP, 0, 0, 16, 16, NULL, NULL, wc.hInstance, NULL);
    if (!hwnd)
        return NULL;
    HDC dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd, want;
    memset(&pfd, 0, sizeof pfd);
    memset(&want, 0, sizeof want);
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    int pf = ChoosePixelFormat(dc, &pfd);
    if (pf && DescribePixelFormat(dc, pf, sizeof want, &want) && !(want.dwFlags & PFD_SWAP_COPY))
        pf = copy_twin(dc, &want);
    if (!pf || !SetPixelFormat(dc, pf, &pfd)) {
        rt_log("[window] no copy-swap pixel format (%lu); SDL chooses\n", GetLastError());
        ReleaseDC(hwnd, dc);
        DestroyWindow(hwnd);
        return NULL;
    }
    ReleaseDC(hwnd, dc);
    return hwnd;
}

static void log_format(void)
{
    HWND hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(ui_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    HDC dc = hwnd ? GetDC(hwnd) : NULL;
    if (!dc)
        return;
    PIXELFORMATDESCRIPTOR got;
    memset(&got, 0, sizeof got);
    int pf = GetPixelFormat(dc);
    DescribePixelFormat(dc, pf, sizeof got, &got);
    ReleaseDC(hwnd, dc);
    rt_log("[window] pixel format %d: %s swap, colour %d, alpha %d, depth %d, stencil %d\n", pf,
           got.dwFlags & PFD_SWAP_COPY ? "copy" : got.dwFlags & PFD_SWAP_EXCHANGE ? "exchange" : "undefined",
           got.cColorBits, got.cAlphaBits, got.cDepthBits, got.cStencilBits);
}

void win_desktop_size(int *w, int *h)
{
    *w = desk_w;
    *h = desk_h;
}

void win_create(void)
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
        rt_fatal("SDL_Init: %s", SDL_GetError());
    int mode = rt_config_int("DISPLAY_MODE"), four_three = rt_config_int("ASPECT_4_3") != 0;
    read_rates();
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    const SDL_DisplayMode *desk = SDL_GetDesktopDisplayMode(display);
    if (desk)
        desk_w = desk->w, desk_h = desk->h;
    int ww, wh;
    window_size(&ww, &wh);
    int rw = mode ? desk_w : ww, rh = mode ? desk_h : wh;
    mode_on = mode, win_w = ww, win_h = wh;
    full_w = rt_config_int("FULLSCREEN_WIDTH"), full_h = rt_config_int("FULLSCREEN_HEIGHT");
    exclusive = mode == 2 && pick_full_mode(full_w, full_h);
    if (exclusive)
        rw = full_mode.w, rh = full_mode.h;
    focus_loss_policy();
    screen_for(rw, rh, four_three);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, RT_GAME_TITLE);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, ww);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, wh);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    HWND format_of = format_window();
    if (format_of)
        SDL_SetPointerProperty(props, SDL_PROP_WINDOW_CREATE_WIN32_PIXEL_FORMAT_HWND_POINTER, format_of);
    ui_window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (format_of)
        DestroyWindow(format_of);
    if (!ui_window)
        rt_fatal("SDL_CreateWindow: %s", SDL_GetError());
    log_format();
    set_icon();
    rt_log("[window] %s %dx%d; the game's screen %.0f x 768 points at scale %.4f (%.0f x %.0f pixels); fps cap %d, "
           "vsync %s\n", exclusive ? "exclusive full screen" : mode ? "borderless full screen" : "window", rw, rh,
           ui_screen_h, ui_scale, ui_screen_h * ui_scale, UI_SCREEN_W * ui_scale, fps_cap, vsync ? "on" : "off");
    if (mode)
        win_toggle_fullscreen();
}

void win_toggle_fullscreen(void)
{
    int on = !full_on, captured = SDL_GetWindowRelativeMouseMode(ui_window);
    if (captured)
        SDL_SetWindowRelativeMouseMode(ui_window, false);
    if (on && !SDL_SetWindowFullscreenMode(ui_window, exclusive ? &full_mode : NULL))
        rt_log("[window] full-screen mode: %s\n", SDL_GetError());
    if (!SDL_SetWindowFullscreen(ui_window, on))
        rt_log("[window] full screen %s: %s\n", on ? "on" : "off", SDL_GetError());
    else
        full_on = on;
    if (!SDL_SyncWindow(ui_window))
        rt_log("[window] full screen %s: not done after the wait\n", on ? "on" : "off");
    if (captured)
        SDL_SetWindowRelativeMouseMode(ui_window, true);
    stale = 1;
}

void win_apply_settings(void)
{
    read_rates();
    int mode = rt_config_int("DISPLAY_MODE"), ww, wh;
    int fw = rt_config_int("FULLSCREEN_WIDTH"), fh = rt_config_int("FULLSCREEN_HEIGHT");
    window_size(&ww, &wh);
    if (ww != win_w || wh != win_h) {
        win_w = ww, win_h = wh;
        if (!SDL_SetWindowSize(ui_window, ww, wh))
            rt_log("[window] window size %dx%d: %s\n", ww, wh, SDL_GetError());
        else if (!full_on)
            SDL_SetWindowPosition(ui_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    if (mode == mode_on && (mode != 2 || (fw == full_w && fh == full_h)))
        return;
    rt_log("[window] display mode %d -> %d\n", mode_on, mode);
    mode_on = mode, full_w = fw, full_h = fh;
    exclusive = mode == 2 && pick_full_mode(fw, fh);
    focus_loss_policy();
    if (mode && full_on) {
        if (!SDL_SetWindowFullscreenMode(ui_window, exclusive ? &full_mode : NULL))
            rt_log("[window] full-screen mode: %s\n", SDL_GetError());
        SDL_SyncWindow(ui_window);
        stale = 1;
    } else if (!mode != !full_on) {
        win_toggle_fullscreen();
    }
}

void win_mark_stale(void) { stale = 1; }
int win_stale(void) { return stale; }

static void wait_until(Uint64 t)
{
    Uint64 now = SDL_GetTicksNS();
    if (t > now + SPIN_NS)
        SDL_DelayPrecise(t - now - SPIN_NS);
    while (SDL_GetTicksNS() < t)
        SwitchToThread();
}

static void pace(void)
{
    float cap = vsync ? vsync_backstop : (float)fps_cap;
    if (throttle) {
        SDL_WindowFlags f = SDL_GetWindowFlags(ui_window);
        int lim = f & SDL_WINDOW_MINIMIZED ? minimized_fps : f & SDL_WINDOW_INPUT_FOCUS ? 0 : background_fps;
        if (lim > 0 && (cap <= 0 || (float)lim < cap))
            cap = (float)lim;
    }
    if (cap <= 0)
        return;
    Uint64 period = (Uint64)((double)SDL_NS_PER_SECOND / cap), now = SDL_GetTicksNS();
    if (next_frame_ns > now + period)
        next_frame_ns = now + period;
    if (now < next_frame_ns) {
        wait_until(next_frame_ns);
        next_frame_ns += period;
    } else {
        next_frame_ns = now + period;
    }
}

static void fit(float W, float H, float *sc, float *ox, float *oy)
{
    *sc = fminf(W / UI_SCREEN_H, H / UI_SCREEN_W);
    *ox = (W - UI_SCREEN_H * *sc) / 2;
    *oy = (H - UI_SCREEN_W * *sc) / 2;
}

int win_to_landscape(float wx, float wy, float *lx, float *ly)
{
    int W, H;
    float sc, ox, oy;
    SDL_GetWindowSize(ui_window, &W, &H);
    fit((float)W, (float)H, &sc, &ox, &oy);
    if (sc <= 0)
        return 0;
    *lx = (wx - ox) / sc;
    *ly = (wy - oy) / sc;
    return *lx >= 0 && *ly >= 0 && *lx < UI_SCREEN_H && *ly < UI_SCREEN_W;
}

void win_shots(const char *dir, double every)
{
    shot_dir = dir;
    shot_every_ms = every > 0 ? (Uint64)(every * 1000.0) : 5000;
    CreateDirectoryA(dir, NULL);
}

void win_screenshot(void) { SDL_SetAtomicInt(&shot_wanted, 1); }

static SDL_Surface *read_back(int W, int H)
{
    SDL_Surface *s = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_ABGR8888);
    if (!s)
        return NULL;
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, s->pixels);
    return s;
}

static int png_write(void *arg)
{
    PngJob *job = arg;
    SDL_Surface *rgb = NULL;
    if (!SDL_FlipSurface(job->pixels, SDL_FLIP_VERTICAL))
        goto fail;
    rgb = SDL_ConvertSurface(job->pixels, SDL_PIXELFORMAT_RGB24);
    if (!rgb || !SDL_SavePNG(rgb, job->path))
        goto fail;
    rt_log("[window] screenshot screenshots" RT_SEP "%s\n", job->name);
    goto cleanup;
fail:
    rt_log("[window] screenshot %s: %s\n", job->name, SDL_GetError());
cleanup:
    SDL_DestroySurface(rgb);
    SDL_DestroySurface(job->pixels);
    free(job);
    rt_write_end();
    return 0;
}

static void screenshot(int W, int H)
{
    char dir[MAX_PATH * 2];
    snprintf(dir, sizeof dir, "%s" RT_SEP "screenshots", rt_home_dir());
    if (!SDL_CreateDirectory(dir)) {
        rt_log("[window] screenshots folder: %s\n", SDL_GetError());
        return;
    }
    PngJob *job = calloc(1, sizeof *job);
    if (!job) {
        rt_log("[window] screenshot: out of memory\n");
        return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    for (unsigned k = 0;; k++) {
        snprintf(job->name, sizeof job->name, k ? "Gangstar_%04u-%02u-%02u_%02u-%02u-%02u-%03u_%u.png"
                                                : "Gangstar_%04u-%02u-%02u_%02u-%02u-%02u-%03u.png",
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, k);
        snprintf(job->path, sizeof job->path, "%s" RT_SEP "%s", dir, job->name);
        if (!SDL_GetPathInfo(job->path, NULL))
            break;
    }
    job->pixels = read_back(W, H);
    if (job->pixels) {
        rt_write_begin();
        SDL_Thread *th = SDL_CreateThread(png_write, "screenshot", job);
        if (th) {
            SDL_DetachThread(th);
            return;
        }
        rt_write_end();
    }
    rt_log("[window] screenshot %s: %s\n", job->name, SDL_GetError());
    SDL_DestroySurface(job->pixels);
    free(job);
}

static void shot(int W, int H)
{
    if (SDL_CompareAndSwapAtomicInt(&shot_wanted, 1, 0))
        screenshot(W, H);
    Uint64 now = SDL_GetTicks();
    if (!shot_dir || now < shot_next)
        return;
    shot_next = now + shot_every_ms;
    char path[MAX_PATH];
    snprintf(path, sizeof path, "%s" RT_SEP "shot_%03u.bmp", shot_dir, shot_n++);
    SDL_Surface *s = read_back(W, H);
    if (!s)
        goto cleanup;
    if (!SDL_FlipSurface(s, SDL_FLIP_VERTICAL) || !SDL_SaveBMP(s, path))
        rt_log("[window] screenshot %s: %s\n", path, SDL_GetError());
    else
        rt_log("[window] screenshot %s (frame %u)\n", path, eagl_frames());
cleanup:
    SDL_DestroySurface(s);
}

static int present_init(void)
{
    present_gl = SDL_GL_CreateContext(ui_window);
    if (!present_gl) {
        rt_log("[window] present context: %s\n", SDL_GetError());
        return 0;
    }
    gen_fb = (PfnGenFramebuffers)(void *)SDL_GL_GetProcAddress("glGenFramebuffers");
    bind_fb = (PfnBindFramebuffer)(void *)SDL_GL_GetProcAddress("glBindFramebuffer");
    fb_rb = (PfnFramebufferRenderbuffer)(void *)SDL_GL_GetProcAddress("glFramebufferRenderbuffer");
    fb_tex = (PfnFramebufferTexture2D)(void *)SDL_GL_GetProcAddress("glFramebufferTexture2D");
    blit = (PfnBlitFramebuffer)(void *)SDL_GL_GetProcAddress("glBlitFramebuffer");
    if (!gen_fb || !bind_fb || !fb_rb || !fb_tex || !blit)
        rt_fatal("OpenGL: framebuffer objects missing in the present context");
    gen_fb(1, &src_fbo);
    gen_fb(1, &dst_fbo);
    glGenTextures(1, &tex);
    rt_log("[window] present context ready, vsync %s\n", vsync ? "on" : "off");
    return 1;
}

void win_present(u32 rb, int w, int h, id layer)
{
    if (movie_on)
        return;
    SDL_GLContext game = SDL_GL_GetCurrentContext();
    if (!present_gl) {
        if (!present_init())
            return;
    } else if (!SDL_GL_MakeCurrent(ui_window, present_gl)) {
        rt_log("[window] present: %s\n", SDL_GetError());
        return;
    }
    Uint64 now = SDL_GetTicksNS();
    if (interval < 0 || stale || now - hz_checked >= HZ_CHECK_NS) {
        hz_checked = now;
        pick_interval();
    }
    if (swap_set != interval) {
        swap_set = interval;
        if (!SDL_GL_SetSwapInterval(interval))
            rt_log("[window] swap interval %d: %s\n", interval, SDL_GetError());
    }
    if (tex_w != w || tex_h != h) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        bind_fb(GL_DRAW_FRAMEBUFFER, dst_fbo);
        fb_tex(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        tex_w = w, tex_h = h;
    }
    bind_fb(GL_READ_FRAMEBUFFER, src_fbo);
    fb_rb(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    bind_fb(GL_DRAW_FRAMEBUFFER, dst_fbo);
    blit(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    bind_fb(GL_FRAMEBUFFER, 0);

    int W, H;
    SDL_GetWindowSizeInPixels(ui_window, &W, &H);
    stale = 0;
    float lw = UI_SCREEN_W, lh = UI_SCREEN_H, ls = 1;
    RtAffine m = {1, 0, 0, 1, 0, 0};
    if (layer) {
        ui_layer_size(layer, &lw, &lh, &ls);
        id v = ui_layer_view(layer);
        if (v)
            ui_view_to_screen(v, &m);
    }
    float sc, ox, oy;
    fit((float)W, (float)H, &sc, &ox, &oy);
    static const float st[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBegin(GL_QUADS);
    for (int i = 0; i < 4; i++) {
        float px = st[i][0] * lw, py = (1 - st[i][1]) * lh;
        float sx = m.a * px + m.c * py + m.tx, sy = m.b * px + m.d * py + m.ty;
        float lx = UI_ORIENTATION == 3 ? sy : UI_SCREEN_H - sy, ly = UI_ORIENTATION == 3 ? UI_SCREEN_W - sx : sx;
        glTexCoord2f(st[i][0], st[i][1]);
        glVertex2f(2 * (ox + lx * sc) / W - 1, 1 - 2 * (oy + ly * sc) / H);
    }
    glEnd();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    game_overlay(W, H);
    shot(W, H);
    pace();
    SDL_GL_SwapWindow(ui_window);
    shown++;
    SDL_GL_MakeCurrent(ui_window, game);
}

int win_pump_idle(void)
{
    static u32 last;
    if (shown == last)
        return 1;
    last = shown;
    SwitchToThread();
    return 0;
}

void win_movie_frame(const u8 *bgrx, int w, int h)
{
    SDL_GLContext game = SDL_GL_GetCurrentContext();
    if (!present_gl) {
        if (!present_init())
            return;
    } else if (!SDL_GL_MakeCurrent(ui_window, present_gl)) {
        rt_log("[window] movie frame: %s\n", SDL_GetError());
        return;
    }
    if (!movie_tex)
        glGenTextures(1, &movie_tex);
    glBindTexture(GL_TEXTURE_2D, movie_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, bgrx);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    int W, H;
    SDL_GetWindowSizeInPixels(ui_window, &W, &H);
    float sc = fminf((float)W / (float)w, (float)H / (float)h), qw = w * sc / W, qh = h * sc / H;
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glEnable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 1), glVertex2f(-qw, -qh);
    glTexCoord2f(1, 1), glVertex2f(qw, -qh);
    glTexCoord2f(1, 0), glVertex2f(qw, qh);
    glTexCoord2f(0, 0), glVertex2f(-qw, qh);
    glEnd();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    shot(W, H);
    SDL_GL_SwapWindow(ui_window);
    SDL_GL_MakeCurrent(ui_window, game);
    movie_on = 1;
}

void win_movie_end(void)
{
    movie_on = 0;
}
