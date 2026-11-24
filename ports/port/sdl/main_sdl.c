/*
 * main_sdl.c  The PC front end on SDL3 (with the GPU renderer) or SDL2: the window, the frame loop, input
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "frame_log.h"
#include "sdl_front.h"
#ifdef MVC2_SDL3
#include <SDL3/SDL_main.h>
#endif

#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#ifdef MVC2_SDL3
#include "rd_gpu.h"
#endif
#include "input_sdl.h"
#include "menu_sdl.h"
#include "patch_dll.h"
#include "replay.h"
#include "replay_store.h"
#include "ggpo_glue.h"
#include "uri_ipc.h"
#include "net_ui.h"
#include "savestate.h"
#include "training.h"
#include "training_displays.h"
#include "training_movelist.h"
#include "training_dummy.h"
#include "training_dummy_rec.h"
#include "training_measure.h"
#include "training_rec.h"
#include "training_play.h"
#include "versus_rec.h"
#include "vs_names.h"
#include "playback.h"
#include "hunt.h"
#include "mod_version.h"

void sdl_audio_open(void);         /* sdl_audio.c */
void sdl_audio_frame(void);
void sdl_audio_step_silent(void);
void sdl_audio_close(void);
void snd_close(void);

static SDL_Window* window;
static SDL_Renderer* renderer;
static SDL_Texture* screen;

#ifdef MVC2_SDL3
static SDL_GPUDevice* gpu;
static SDL_Texture* gpu_screen;
#else
#define gpu 0
#endif
static HOST_INPUT input;

const HOST_INPUT* host_input(void) {
    return &input;
}

void host_set_input(const HOST_INPUT* in) {
    if (in != NULL) {
        input = *in;
    }
}

static unsigned presented;
static int switch_req;      /* F9 */
static int coin_req;
static int select_req[2];   /* a test run's "select" press */
static int test_run;        /* MVC2_FRAMES or headless run: no focus steal, press list only */

int host_is_headless(void) {
    return test_run;
}

/* MVC2_PRESS=[n][+dur]:[p1:|p2:]key,...: player holds key for dur frames (default 5); coin/switch/test at n */
static void pressed(uint32_t out_bits[2]) {
    static const struct {
        const char* name;
        uint32_t bit;
    } keys[] = {
        { "start", JVS_START }, { "service", JVS_SERVICE }, { "up", JVS_UP }, { "down", JVS_DOWN },
        { "left", JVS_LEFT }, { "right", JVS_RIGHT }, { "b1", JVS_B1 }, { "b2", JVS_B2 },
        { "b3", JVS_B3 }, { "b4", JVS_B4 }, { "b5", JVS_B5 }, { "b6", JVS_B6 },
        { "dash", HOST_DASH }, { "sjump", HOST_SJUMP },
    };
    const char* p = getenv("MVC2_PRESS");
    out_bits[0] = 0;
    out_bits[1] = 0;
    while (p != NULL && *p != 0) {
        unsigned at = 0, dur = 5;
        int pl = 0, used = 0;
        char rest[32];
        const char* keyname = rest;
        if (sscanf(p, "%u+%u:%31[^,]", &at, &dur, rest) == 3) {
            used = 1;
        } else if (sscanf(p, "%u:%31[^,]", &at, rest) == 2) {
            dur = 5;
            used = 1;
        }
        if (used) {
            if (strncmp(keyname, "p1:", 3) == 0) {
                pl = 0;
                keyname += 3;
            } else if (strncmp(keyname, "p2:", 3) == 0) {
                pl = 1;
                keyname += 3;
            }
            if (presented == at && strcmp(keyname, "switch") == 0) {
                switch_req = 1;
            } else if (presented == at && strcmp(keyname, "coin") == 0) {
                coin_req = 1;
            } else if (presented == at && strcmp(keyname, "select") == 0) {
                select_req[pl] = 1;
            } else if (presented >= at && presented < at + dur) {
                size_t i;
                for (i = 0; i < sizeof keys / sizeof keys[0]; i++) {
                    if (strcmp(keyname, keys[i].name) == 0) {
                        out_bits[pl] |= keys[i].bit;
                        break;
                    }
                }
            }
        }
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : NULL;
    }
}

static int hunting, hunt_done;

static void read_input(void) {
    if (hunting) {
        hunt_done = hunt_frame(&input, presented);
        input.test = 0;
        return;
    }
    pressed(input.player);
    input.coin = 0;
    input.test = 0;
    if (!test_run) {
        input_keys_off(vs_names_wants_text());     /* a name box types with the keyboard */
        input_read(&input);
        if (key_held(SDL_SCANCODE_9)) {
            input.player[0] |= JVS_SERVICE;
        }
        input.test = key_held(SDL_SCANCODE_F2);
        if (training_movelist_is_open()) {
            /* the movelist takes the arrow keys to scroll: they are not the fighter's while it is up */
            input.player[0] &= ~(JVS_UP | JVS_DOWN | JVS_LEFT | JVS_RIGHT);
        }
    }
    if (coin_req) {
        input.coin = 1;
        coin_req = 0;
    }
    {
        /* SELECT at the versus select: a player's name box (vs_names.c) */
        static int select_was[2];
        int sel[2], pl;
        for (pl = 0; pl < 2; pl++) {
            int held = !test_run && input_select_held(pl);
            sel[pl] = select_req[pl] || (held && !select_was[pl]);
            select_was[pl] = held;
            select_req[pl] = 0;
        }
        vs_names_frame(&input, sel);
    }
}

static uint32_t frame[RD_WIDTH * RD_HEIGHT];

static void put32(unsigned char* p, uint32_t v) {
    p[0] = v & 0xFF, p[1] = v >> 8 & 0xFF, p[2] = v >> 16 & 0xFF, p[3] = v >> 24;
}

/* SDL2's BMP header (BITMAPV4HEADER), so shots match whichever SDL is used */
static void save_bmp(const char* name, const uint32_t* argb, int w, int h) {
    unsigned char hd[122];
    uint32_t* row = malloc((size_t)w * 4);
    FILE* f = row != NULL ? fopen(name, "wb") : NULL;
    int y, x;
    if (f == NULL) {
        free(row);
        return;
    }
    memset(hd, 0, sizeof hd);
    hd[0] = 'B', hd[1] = 'M';
    put32(hd + 2, sizeof hd + (uint32_t)(w * h * 4));
    put32(hd + 10, sizeof hd);
    put32(hd + 14, 108);
    put32(hd + 18, (uint32_t)w);
    put32(hd + 22, (uint32_t)h);
    hd[26] = 1, hd[28] = 32, hd[30] = 3;
    put32(hd + 34, (uint32_t)(w * h * 4));
    put32(hd + 54, 0x00FF0000), put32(hd + 58, 0x0000FF00), put32(hd + 62, 0x000000FF), put32(hd + 66, 0xFF000000);
    put32(hd + 70, 0x57696E20);             /* "Win " */
    fwrite(hd, sizeof hd, 1, f);
    for (y = h - 1; y >= 0; y--) {
        for (x = 0; x < w; x++) {
            put32((unsigned char*)&row[x], argb[(size_t)y * w + x]);
        }
        fwrite(row, (size_t)w * 4, 1, f);
    }
    fclose(f);
    free(row);
}

/* the GPU's frame read back, at most once a frame */
#ifdef MVC2_SDL3
static int frame_read;
#endif

static void read_frame(void) {
#ifdef MVC2_SDL3
    if (gpu && !frame_read) {
        frame_read = rd_gpu_read(frame);
    }
#endif
}

/* MVC2_SHOT=n,m,...: frames saved as shot_n.bmp */
static int shot_due(void) {
    const char* list = getenv("MVC2_SHOT");
    char want[16];
    if (list == NULL) {
        return 0;
    }
    snprintf(want, sizeof want, "%u", presented);
    for (;;) {
        size_t n = strcspn(list, ",");
        if (n == strlen(want) && strncmp(list, want, n) == 0) {
            return 1;
        }
        if (list[n] == 0) {
            return 0;
        }
        list += n + 1;
    }
}

static void screenshot_buf(const uint32_t* custom_buf) {
    char name[32];
    if (!shot_due()) {
        return;
    }
    snprintf(name, sizeof name, "shot_%u.bmp", presented);
    if (custom_buf != NULL) {
        save_bmp(name, custom_buf, RD_WIDTH, RD_HEIGHT);
        return;
    }
#ifdef MVC2_SDL3
    /* MVC2_SHOTVIEW=1: the picture as the window shows it */
    if (gpu && getenv("MVC2_SHOTVIEW") != NULL) {
        int w, h;
        uint32_t* big;
        rd_gpu_frame_size(&w, &h);
        big = malloc((size_t)w * h * 4);
        if (big != NULL && rd_gpu_read_view(big)) {
            save_bmp(name, big, w, h);
        }
        free(big);
        return;
    }
#endif
    read_frame();
    save_bmp(name, frame, RD_WIDTH, RD_HEIGHT);
}

static void draw_hud_layers(uint32_t* buf) {
    training_draw_hud(buf, RD_WIDTH, RD_HEIGHT);
    training_dummy_draw_hud(buf, RD_WIDTH, RD_HEIGHT);
    trplay_draw_hud(buf, RD_WIDTH, RD_HEIGHT);
    vs_names_draw(buf, RD_WIDTH, RD_HEIGHT);
    training_displays_draw_hud(buf, RD_WIDTH, RD_HEIGHT);
    training_movelist_draw_hud(buf, RD_WIDTH, RD_HEIGHT);
}

/* the HUDs are their own layer over the picture: a shot taken under one gets them drawn in */
static void screenshot(void) {
    static uint32_t with_hud[RD_WIDTH * RD_HEIGHT];
    int want_hud = training_has_hud() || training_dummy_has_hud() || trplay_has_hud() ||
                   vs_names_has_hud() || training_displays_has_hud() || training_movelist_has_hud();
    if (shot_due() && want_hud) {
#ifdef MVC2_SDL3
        if (gpu && getenv("MVC2_SHOTVIEW") != NULL) {
            static uint32_t hud_only[RD_WIDTH * RD_HEIGHT];
            int w, h;
            uint32_t* big;
            char name[32];
            memset(hud_only, 0, sizeof hud_only);
            draw_hud_layers(hud_only);
            rd_gpu_frame_size(&w, &h);
            big = malloc((size_t)w * h * 4);
            if (big != NULL && rd_gpu_read_view(big)) {
                training_displays_draw_view_argb(big, w, h, hud_only, RD_WIDTH, RD_HEIGHT);
                snprintf(name, sizeof name, "shot_%u.bmp", presented);
                save_bmp(name, big, w, h);
            }
            free(big);
            return;
        }
#endif
        read_frame();
        memcpy(with_hud, frame, sizeof with_hud);
        training_displays_draw_boxes_argb(with_hud, RD_WIDTH, RD_HEIGHT);
        draw_hud_layers(with_hud);
        screenshot_buf(with_hud);
        return;
    }
    screenshot_buf(NULL);
}

/* both boards: a 27 MHz pixel clock, 858 by 525 */
static double base_frame_rate = 27000000.0 / (858.0 * 525.0);
static double frame_rate = 27000000.0 / (858.0 * 525.0);
static double rate_scale = 1.0;
static Uint64 next_frame;

void pace_set_rate_scale(double scale) {
    if (scale < 0.90) {
        scale = 0.90;
    }
    if (scale > 1.10) {
        scale = 1.10;
    }
    rate_scale = scale;
    if (base_frame_rate > 0.0) {
        frame_rate = base_frame_rate * rate_scale;
    }
}

static void pace_init(void) {
    const char* fps = getenv("MVC2_FPS");
    if (fps != NULL) {
        base_frame_rate = atof(fps);
    } else if (test_run || getenv("MVC2_FRAMES") != NULL) {
        base_frame_rate = 0;
    }
    frame_rate = base_frame_rate * rate_scale;
}

/* sleep most of the way, then spin the last 2 ms */
static void pace(void) {
    Uint64 now, freq = SDL_GetPerformanceFrequency(), step;
    if (frame_rate <= 0) {
        return;
    }
    step = (Uint64)(freq / frame_rate);
    now = SDL_GetPerformanceCounter();
    if (next_frame == 0 || now > next_frame + step * 4) {
        next_frame = now;   /* after a stall, don't catch up */
    }
    while (now < next_frame) {
        Uint64 left_ms = (next_frame - now) * 1000 / freq;
        if (left_ms > 2) {
            SDL_Delay((Uint32)(left_ms - 2));
        }
        now = SDL_GetPerformanceCounter();
    }
    next_frame += step;
}

static int scaling;     /* 0 aspect, 1 integer, 2 stretch */

#ifdef MVC2_SDL3
static SDL_GPUTexture* gpu_wrapped;     /* gpu_screen's */
static int gpu_wrapped_w, gpu_wrapped_h;
static int gpu_one_to_one;  /* the frame shown pixel for pixel, in the middle of the window */

/* the GPU's picture settings from mvc2.cfg (overridden by MVC2_* env vars) */
static float view_res;
static int view_aa = 1, view_sprites = RD_SPRITES_SHARP, view_hud = RD_HUD_ARCADE, view_grid;
static int view_aspect = RD_ASPECT_4_3, view_tex_filter = RD_FILTER_OFF;
static int view_filter_target = RD_FTARGET_ALL, view_filter_scale = 2, view_aniso = 1;
static const char* const sprite_names[] = { "arcade", "sharp", "pixel", "smooth", "texel" };
static const char* const hud_names[] = { "sharp", "smooth", "arcade" };
static const char* const aspect_names[] = { "4:3", "16:9" };
static const char* const filter_names[] = { "off", "bilinear", "cubic", "xbr", "nnedi3", "artcnn" };
static const char* const ftarget_names[] = { "all", "sprites", "3d" };

static const char* cfg_or_env(const char* env, const char* key) {
    const char* e = env != NULL ? getenv(env) : NULL;
    return (e != NULL && e[0] != 0) ? e : config_get(key);
}

static void set_scaling(void);

void view_settings(void) {
    const char* r = cfg_or_env("MVC2_RESOLUTION", "resolution");
    const char* a = cfg_or_env("MVC2_AA", "aa");
    const char* sp = cfg_or_env("MVC2_SPRITES", "sprites");
    const char* hud = cfg_or_env("MVC2_HUD", "hud");
    const char* grid = cfg_or_env("MVC2_TEXEL_GRID", "texel_grid");
    const char* asp = cfg_or_env("MVC2_ASPECT", "aspect");
    const char* fil = cfg_or_env("MVC2_TEX_FILTER", "tex_filter");
    const char* ftg = cfg_or_env("MVC2_FILTER_TARGET", "filter_target");
    const char* fsc = cfg_or_env("MVC2_FILTER_SCALE", "filter_scale");
    const char* ani = cfg_or_env("MVC2_ANISO", "aniso");
    int i;
    view_res = r != NULL && atof(r) >= 1 ? (float)atof(r) : 0;
    view_aa = a != NULL && atoi(a) > 0 ? atoi(a) : 1;
    view_aa = view_aa > 4 ? 4 : view_aa;
    view_sprites = RD_SPRITES_SHARP;
    for (i = 0; i < (int)(sizeof sprite_names / sizeof sprite_names[0]); i++) {
        if (sp != NULL && strcmp(sp, sprite_names[i]) == 0) {
            view_sprites = i;
        }
    }
    view_grid = grid == NULL || strcmp(grid, "object") != 0;
    view_hud = RD_HUD_ARCADE;
    for (i = 0; i < (int)(sizeof hud_names / sizeof hud_names[0]); i++) {
        if (hud != NULL && strcmp(hud, hud_names[i]) == 0) {
            view_hud = i;
        }
    }
    view_aspect = RD_ASPECT_4_3;
    for (i = 0; i < (int)(sizeof aspect_names / sizeof aspect_names[0]); i++) {
        if (asp != NULL && strcmp(asp, aspect_names[i]) == 0) {
            view_aspect = i;
        }
    }
    view_tex_filter = RD_FILTER_OFF;
    for (i = 0; i < (int)(sizeof filter_names / sizeof filter_names[0]); i++) {
        if (fil != NULL && strcmp(fil, filter_names[i]) == 0) {
            view_tex_filter = i;
        }
    }
    view_filter_target = RD_FTARGET_ALL;
    for (i = 0; i < (int)(sizeof ftarget_names / sizeof ftarget_names[0]); i++) {
        if (ftg != NULL && strcmp(ftg, ftarget_names[i]) == 0) {
            view_filter_target = i;
        }
    }
    view_filter_scale = (fsc != NULL && atoi(fsc) >= 4) ? 4 : 2;
    view_aniso = ani == NULL || (strcmp(ani, "off") != 0 && strcmp(ani, "0") != 0);
    if (renderer != NULL) {
        set_scaling();
    }
}

/* the game's picture's size in the window, in pixels */
static void view_size(int* w, int* h) {
    SDL_FRect r;
    *w = *h = 0;
    if (SDL_GetRenderLogicalPresentationRect(renderer, &r) && r.w >= 1 && r.h >= 1) {
        *w = (int)(r.w + 0.5f), *h = (int)(r.h + 0.5f);
    }
}

static SDL_Texture* gpu_frame(void) {
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(gpu);
    SDL_GPUTexture* t;
    int w, h;
    if (cmd == NULL) {
        return gpu_screen;
    }
    view_size(&w, &h);
    gpu_one_to_one = 0;
    if (view_aspect == RD_ASPECT_4_3 && view_sprites == RD_SPRITES_TEXEL && scaling == 1) {
        /* texel sprites in whole pixels: 2688 by 2016 when it fits, 7 by 9 to a character's pixel, else the largest
           whole multiple of 640 by 480; each shown pixel for pixel */
        int ow, oh, fw, fh;
        float res = view_res;
        SDL_GetRenderOutputSize(renderer, &ow, &oh);
        if (res <= 0) {
            int k = oh / RD_HEIGHT < ow / RD_WIDTH ? oh / RD_HEIGHT : ow / RD_WIDTH;
            res = ow >= 2688 && oh >= 2016 ? 4.2f : k < 1 ? 1 : (float)k;
        }
        fh = 3 * (int)(RD_HEIGHT * res / 3 + 0.5f), fw = fh / 3 * 4;
        if (fw <= ow && fh <= oh) {
            w = fw, h = fh, gpu_one_to_one = 1;
        }
        rd_gpu_view(res * (view_aa < 1 ? 1 : view_aa), 1, w, h, view_sprites);
    } else {
        rd_gpu_view(view_res, view_aa, w, h, view_sprites);
    }
    rd_gpu_hud(view_hud);
    rd_gpu_texel_grid(view_grid);
    rd_gpu_aspect(view_aspect);
    rd_gpu_filter(view_tex_filter, view_filter_target, view_filter_scale);
    rd_gpu_aniso(view_aniso);
    t = rd_gpu_end_frame(cmd);
    rd_gpu_submit(cmd);
    rd_gpu_frame_size(&w, &h);
    if (gpu_screen != NULL && (t != gpu_wrapped || w != gpu_wrapped_w || h != gpu_wrapped_h)) {
        SDL_DestroyTexture(gpu_screen);
        gpu_screen = NULL;
    }
    if (gpu_screen == NULL && t != NULL) {
        SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ABGR8888);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
        SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, t);
        gpu_screen = SDL_CreateTextureWithProperties(renderer, props);
        SDL_DestroyProperties(props);
        if (gpu_screen != NULL) {
            SDL_SetTextureScaleMode(gpu_screen, SDL_SCALEMODE_NEAREST);
        }
        gpu_wrapped = t, gpu_wrapped_w = w, gpu_wrapped_h = h;
    }
    return gpu_screen;
}
#endif

/* F3: the game's and the drawing's time a frame, and the frame rate, averaged over half a second */
enum { TIMES_W = 240, TIMES_H = 12 };
static int times_on;
static SDL_Texture* times_tex;
static SDL_Texture* hud_tex;
static uint32_t hud_buf[RD_WIDTH * RD_HEIGHT];
static Uint64 game_ticks, draw_ticks, present_ticks, times_start;
static unsigned times_frames;

static void times_update(void) {
    static uint32_t text[TIMES_W * TIMES_H];
    char line[64];
    double freq = (double)SDL_GetPerformanceFrequency();
    Uint64 now = SDL_GetPerformanceCounter();
    int i;
    if (times_start == 0) {
        game_ticks = draw_ticks = 0, times_frames = 0, times_start = now;
        return;
    }
    if (now - times_start < freq / 2) {
        return;
    }
    snprintf(line, sizeof line, "GAME %5.1f MS  DRAW %5.1f MS  %5.1f FPS", game_ticks * 1000.0 / freq / times_frames,
             draw_ticks * 1000.0 / freq / times_frames, times_frames * freq / (now - times_start));
    game_ticks = draw_ticks = 0, times_frames = 0, times_start = now;
    if (times_tex == NULL) {
        times_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, TIMES_W, TIMES_H);
        if (times_tex == NULL) {
            return;
        }
        SDL_SetTextureBlendMode(times_tex, SDL_BLENDMODE_BLEND);
#ifdef MVC2_SDL3
        SDL_SetTextureScaleMode(times_tex, SDL_SCALEMODE_NEAREST);
#endif
    }
    for (i = 0; i < TIMES_W * TIMES_H; i++) {
        text[i] = 0xA0000000u;
    }
    menu_text(text, TIMES_W, TIMES_H, 3, 2, line, 0xFFFFFFFFu, 1);
    SDL_UpdateTexture(times_tex, NULL, text, TIMES_W * 4);
}

static void set_scaling(void);

static void show(SDL_Texture* t) {
    SDL_RenderClear(renderer);
#ifdef MVC2_SDL3
    if (gpu && gpu_one_to_one && t != NULL) {
        int ow, oh;
        SDL_FRect r;
        SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_GetRenderOutputSize(renderer, &ow, &oh);
        r.w = (float)t->w, r.h = (float)t->h, r.x = (float)((ow - t->w) / 2), r.y = (float)((oh - t->h) / 2);
        SDL_RenderTexture(renderer, t, NULL, &r);
        set_scaling();
    } else if (gpu && view_aspect == RD_ASPECT_16_9 && t == screen) {
        SDL_FRect r = { 120.0f, 0.0f, 720.0f, 540.0f };
        SDL_RenderTexture(renderer, t, NULL, &r);
    } else
#endif
    SDL_RenderTexture(renderer, t, NULL, NULL);
    {
        int net_hud = net_ui_has_hud() && !net_ui_is_open();
        int tr_hud = (training_has_hud() || training_dummy_has_hud() || trplay_has_hud() ||
                      vs_names_has_hud() || training_displays_has_hud() || training_movelist_has_hud()) &&
                     !menu_active() && !net_ui_is_open();
        if (!menu_active() && !net_ui_is_open()) {
            training_displays_draw_boxes_sdl(renderer, gpu && view_aspect == RD_ASPECT_16_9);
        }
        if (net_hud || tr_hud) {
            if (hud_tex == NULL) {
                hud_tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, RD_WIDTH, RD_HEIGHT);
                if (hud_tex != NULL) {
                    SDL_SetTextureBlendMode(hud_tex, SDL_BLENDMODE_BLEND);
#ifdef MVC2_SDL3
                    SDL_SetTextureScaleMode(hud_tex, SDL_SCALEMODE_NEAREST);
#endif
                }
            }
            if (hud_tex != NULL) {
                memset(hud_buf, 0, sizeof hud_buf);
                if (net_hud) {
                    net_ui_draw_hud(hud_buf, RD_WIDTH, RD_HEIGHT);
                }
                if (tr_hud) {
                    draw_hud_layers(hud_buf);
                }
                SDL_UpdateTexture(hud_tex, NULL, hud_buf, RD_WIDTH * 4);
#ifdef MVC2_SDL3
                if (gpu && view_aspect == RD_ASPECT_16_9) {
                    render_at(renderer, hud_tex, 120, 0, 720, 540);
                } else
#endif
                render_at(renderer, hud_tex, 0, 0, RD_WIDTH, RD_HEIGHT);
            }
        }
    }
    if (times_on && times_tex != NULL) {
        render_at(renderer, times_tex, 4, 4, TIMES_W, TIMES_H);
    }
    pace();
    SDL_RenderPresent(renderer);
}

static Uint64 fl_draw;     /* MVC2_FRAMELOG */
static uint32_t fl_hash;

void host_present(void) {
    SDL_Texture* t = screen;
    Uint64 start;
    if (rd_discard) {
        rd_begin_frame();
        return;
    }
    start = SDL_GetPerformanceCounter();
#ifdef MVC2_SDL3
    if (gpu) {
        t = gpu_frame();
        frame_read = 0;
    } else
#endif
    {
        rd_end_frame(frame, RD_WIDTH);
    }
    rd_begin_frame();
    presented++;
    training_displays_tick();
    training_movelist_tick();
    screenshot();
    if (!gpu) {
        SDL_UpdateTexture(screen, NULL, frame, RD_WIDTH * 4);
    }
    if (getenv("MVC2_FRAMELOG")) {
        uint32_t h = 2166136261u;
        int i;
        for (i = 0; i < RD_WIDTH * RD_HEIGHT; i += 7) {
            h = (h ^ frame[i]) * 16777619u;
        }
        fl_hash = h;
    }
    draw_ticks += SDL_GetPerformanceCounter() - start;
    fl_draw = SDL_GetPerformanceCounter() - start;
    times_frames++;
    if (times_on) {
        times_update();
    }
    show(t);
    present_ticks += SDL_GetPerformanceCounter() - start;
}

#ifdef MVC2_SDL3
#define FULLSCREEN SDL_WINDOW_FULLSCREEN    /* at the desktop's size */
#else
#define FULLSCREEN SDL_WINDOW_FULLSCREEN_DESKTOP
#endif

static const char* const scalings[] = { "aspect", "integer", "stretch" };
static int keep_settings;

static void set_scaling(void) {
    int w, h, small;
#ifdef MVC2_SDL3
    static const SDL_RendererLogicalPresentation mode[] = { SDL_LOGICAL_PRESENTATION_LETTERBOX,
                                                           SDL_LOGICAL_PRESENTATION_INTEGER_SCALE,
                                                           SDL_LOGICAL_PRESENTATION_STRETCH };
    int lw = (gpu && view_aspect == RD_ASPECT_16_9) ? 960 : RD_WIDTH;
    int lh = (gpu && view_aspect == RD_ASPECT_16_9) ? 540 : RD_HEIGHT;
    SDL_GetCurrentRenderOutputSize(renderer, &w, &h);
    small = w < lw || h < lh;
    SDL_SetRenderLogicalPresentation(renderer, lw, lh, mode[scaling == 1 && small ? 0 : scaling]);
#else
    SDL_GetRendererOutputSize(renderer, &w, &h);
    small = w < RD_WIDTH || h < RD_HEIGHT;
    SDL_RenderSetLogicalSize(renderer, scaling == 2 ? 0 : RD_WIDTH, scaling == 2 ? 0 : RD_HEIGHT);
    SDL_RenderSetIntegerScale(renderer, scaling == 1 && !small);
#endif
}

/* the largest whole multiple of 640 by 480 (or 16:9 preset) in nine tenths of the desktop */
static void first_size(int* w, int* h) {
    SDL_Rect r;
    int k = 2;
#ifdef MVC2_SDL3
    if (view_aspect == RD_ASPECT_16_9 && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r)) {
        int max_w = r.w * 9 / 10, max_h = r.h * 9 / 10;
        if (1920 <= max_w && 1080 <= max_h) {
            *w = 1920, *h = 1080;
            return;
        }
        if (1280 <= max_w && 720 <= max_h) {
            *w = 1280, *h = 720;
            return;
        }
        *w = 960, *h = 540;
        return;
    }
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r)) {
#else
    if (SDL_GetDisplayUsableBounds(0, &r) == 0) {
#endif
        k = r.w * 9 / 10 / RD_WIDTH < r.h * 9 / 10 / RD_HEIGHT ? r.w * 9 / 10 / RD_WIDTH : r.h * 9 / 10 / RD_HEIGHT;
        k = k < 1 ? 1 : k;
    }
    *w = RD_WIDTH * k, *h = RD_HEIGHT * k;
}

#ifdef MVC2_SDL3
/* when a step fails, nothing is kept and the software renderer draws */
static void open_gpu(void) {
    /* Respect SDL_GPU_DRIVER when explicitly requested; otherwise try Vulkan first (D3D12 can stall on hyper combos). */
    const char* env_drv = getenv("SDL_GPU_DRIVER");
    const char* drivers[2];
    int i;
    if (env_drv != NULL && env_drv[0] != 0) {
        drivers[0] = NULL;
        drivers[1] = "vulkan";
    } else {
        drivers[0] = "vulkan";
        drivers[1] = NULL;
    }
    for (i = 0; i < 2; i++) {
        gpu = SDL_CreateGPUDevice(RD_GPU_SHADER_FORMATS | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_SPIRV |
                                      SDL_GPU_SHADERFORMAT_MSL, false, drivers[i]);
        if (gpu != NULL) {
            if (rd_gpu_init(gpu)) {
                renderer = SDL_CreateGPURenderer(gpu, window);
                if (renderer != NULL) {
                    host_log("renderer: gpu (%s)", SDL_GetGPUDeviceDriver(gpu));
                    return;
                }
            }
            rd_gpu_quit();
            SDL_DestroyGPUDevice(gpu);
            gpu = NULL;
        }
    }
    host_log("renderer: no gpu (%s), soft", SDL_GetError());
}

/* rd_gpu.c's state starts again with the other program */
static void gpu_restart(int stop) {
    if (!gpu) {
        return;
    }
    if (stop) {
        SDL_DestroyTexture(gpu_screen);
        gpu_screen = NULL;
        rd_gpu_quit();
    } else if (!rd_gpu_init(gpu)) {
        host_log("rd_gpu: could not start again");
    }
}
#else
#define gpu_restart(stop)
#endif

static void sdl_restart_hook(int after) {
    if (!after) {
        gpu_restart(1);
    } else {
        gpu_restart(0);
        rd_quality(config_get("render"));
    }
}

static int make_renderer(int want_gpu) {
#ifdef MVC2_SDL3
    if (want_gpu) {
        open_gpu();
    }
    if (renderer == NULL) {
        renderer = SDL_CreateRenderer(window, NULL);
    }
    if (renderer == NULL) {
        return 0;
    }
    SDL_SetRenderVSync(renderer, 1);
#else
    (void)want_gpu;
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (renderer == NULL) {
        return 0;
    }
#endif
    screen = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, RD_WIDTH, RD_HEIGHT);
#ifdef MVC2_SDL3
    SDL_SetTextureScaleMode(screen, SDL_SCALEMODE_NEAREST);     /* SDL3's default is linear */
#endif
    set_scaling();
    return screen != NULL;
}

int renderer_gpu(void) {
    return gpu != 0;
}

int renderer_set_gpu(int on) {
#ifdef MVC2_SDL3
    SDL_Texture** own[] = { &times_tex, &hud_tex, &screen, &gpu_screen };
    size_t i;
    if ((gpu != NULL) == on) {
        return on;
    }
    read_frame();
    for (i = 0; i < sizeof own / sizeof own[0]; i++) {
        if (*own[i] != NULL) {
            SDL_DestroyTexture(*own[i]);
            *own[i] = NULL;
        }
    }
    SDL_DestroyRenderer(renderer);
    renderer = NULL;
    if (gpu != NULL) {
        rd_gpu_quit();
        SDL_DestroyGPUDevice(gpu);
        gpu = NULL;
    }
    if (!make_renderer(on)) {
        host_log("no renderer: %s", SDL_GetError());
    }
    frame_read = 1;     /* frame holds the last picture */
    return gpu != NULL;
#else
    (void)on;
    return 0;
#endif
}

/* sizes in pixels, so a whole multiple stays sharp at any display scaling */
/* the game's title and the mod's version */
static const char* window_title(void) {
    static char title[128];
    snprintf(title, sizeof title, "%s - UMvSC2 %s", game_title(), mvc2_mod_version);
    return title;
}

static int open_window(void) {
    const char* size = config_get("window");
    const char* full = config_get("fullscreen");
    const char* scale = config_get("scale");
    const char* r;
    int w, h, i;
    keep_settings = !test_run;
    if (!keep_settings) {
        full = NULL;
    }
    if (size == NULL || sscanf(size, "%dx%d", &w, &h) != 2) {
        first_size(&w, &h);
    }
    w = w < RD_WIDTH / 2 ? RD_WIDTH / 2 : w;
    h = h < RD_HEIGHT / 2 ? RD_HEIGHT / 2 : h;
    host_log("UMvSC2 %s", mvc2_mod_version);
#ifdef MVC2_SDL3
    window = SDL_CreateWindow(
        window_title(), w, h,
#ifdef _WIN32
        SDL_WINDOW_RESIZABLE | (test_run ? SDL_WINDOW_HIDDEN : 0) |
#else
        SDL_WINDOW_RESIZABLE | (test_run ? SDL_WINDOW_MINIMIZED : 0) |
#endif
            (full != NULL && strcmp(full, "yes") == 0 ? SDL_WINDOW_FULLSCREEN : 0));
    if (window == NULL) {
        return 0;
    }
    SDL_SetWindowMinimumSize(window, RD_WIDTH / 2, RD_HEIGHT / 2);
#else
    window = SDL_CreateWindow(window_title(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                              SDL_WINDOW_RESIZABLE | (test_run ? SDL_WINDOW_MINIMIZED : 0) |
                                  (full != NULL && strcmp(full, "yes") == 0 ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (window == NULL) {
        return 0;
    }
    SDL_SetWindowMinimumSize(window, RD_WIDTH / 2, RD_HEIGHT / 2);
#endif
    for (i = 0; i < 3; i++) {
        if (scale != NULL && strcmp(scale, scalings[i]) == 0) {
            scaling = i;
        }
    }
    /* the GPU unless mvc2.cfg or MVC2_RENDERER says soft; a test run draws by rd_soft.c's rules unless told gpu */
    r = cfg_or_env("MVC2_RENDERER", "renderer");
    i = make_renderer(r != NULL ? strcmp(r, "soft") != 0 : !test_run);
#if defined(MVC2_SDL3) && defined(_WIN32)
    /* A test run's window stays hidden: shots and checks read the frame buffer, and a shown window, even minimized
       without activation, came back restored and in front of the user's work a moment later. MVC2_SHOW_TEST_WINDOW=1
       shows it minimized, for a run that needs a window on screen. */
    if (test_run && getenv("MVC2_SHOW_TEST_WINDOW") != NULL) {
        HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                 SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
        if (hwnd != NULL) {
            ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
        }
    }
#endif
    training_displays_set_persist(keep_settings);
    training_displays_init();
    training_movelist_init();
    training_dummy_set_persist(keep_settings);
    training_dummy_init();
    return i;
}

/* 1 when the window took the event */
static int window_key(const SDL_Event* e) {
    if (window_resized(e)) {
        set_scaling();
        return 0;
    }
    if (e->type != SDL_EVENT_KEY_DOWN || e->key.repeat) {
        return 0;
    }
    if (key_sym(e) == SDLK_F11 || (key_sym(e) == SDLK_RETURN && key_alt(e))) {
        int full = !(SDL_GetWindowFlags(window) & FULLSCREEN);
#ifdef MVC2_SDL3
        SDL_SetWindowFullscreen(window, full);
#else
        SDL_SetWindowFullscreen(window, full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#endif
        if (keep_settings) {
            config_set("fullscreen", full ? "yes" : "no");
        }
        return 1;
    }
    if (key_sym(e) == SDLK_F3) {
        times_on = !times_on;
        times_start = 0;
        return 1;
    }
    if (key_sym(e) == SDLK_F10) {
        scaling = (scaling + 1) % 3;
        set_scaling();
        if (keep_settings) {
            config_set("scale", scalings[scaling]);
        }
        return 1;
    }
    if (replay_session_is_active()) {
        if (key_sym(e) == SDLK_F5 || key_sym(e) == SDLK_F6) {
            int side = key_sym(e) == SDLK_F5 ? 0 : 1;
            if (pb_takeover() == side) {
                replay_session_exit_takeover();     /* the same key again leaves it */
            } else {
                replay_session_enter_takeover(side);
            }
            return 1;
        }
        if (key_sym(e) == SDLK_F7) {
            replay_session_reset_takeover();
            return 1;
        }
        if (pb_takeover() >= 0) {
            return 0;       /* the playback's keys wait until the takeover is left: they are the game's */
        }
        if (key_sym(e) == SDLK_SPACE || key_sym(e) == SDLK_P) {
            replay_session_toggle_pause();
            return 1;
        }
        if (key_sym(e) == SDLK_PERIOD) {
            replay_session_step_once();
            return 1;
        }
    }
    return 0;
}

static void save_window(void) {
    char size[32];
    const char* was = config_get("window");
    int w, h;
    if (!keep_settings || (SDL_GetWindowFlags(window) & (FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
        return;
    }
    SDL_GetWindowSize(window, &w, &h);
    snprintf(size, sizeof size, "%dx%d", w, h);
    if (was == NULL || strcmp(was, size) != 0) {
        config_set("window", size);
    }
}

static void present_menu(void) {
    static uint32_t shown[RD_WIDTH * RD_HEIGHT];
    read_frame();
    memcpy(shown, frame, sizeof shown);
    menu_draw(shown, RD_WIDTH, RD_HEIGHT);
    presented++;
    screenshot_buf(shown);
    SDL_UpdateTexture(screen, NULL, shown, RD_WIDTH * 4);
    show(screen);
}

static void present_still(void) {
    static uint32_t shown[RD_WIDTH * RD_HEIGHT];
    const uint32_t* still = training_still();
    if (still != NULL) {
        memcpy(shown, still, sizeof shown);
    } else {
        read_frame();
        memcpy(shown, frame, sizeof shown);
    }
    presented++;
    if (still == NULL) {
        screenshot();
    } else if (shot_due()) {
        static uint32_t shot_buf[RD_WIDTH * RD_HEIGHT];
        memcpy(shot_buf, still, sizeof shot_buf);
        training_displays_draw_boxes_argb(shot_buf, RD_WIDTH, RD_HEIGHT);
        draw_hud_layers(shot_buf);
        screenshot_buf(shot_buf);
    }
    SDL_UpdateTexture(screen, NULL, shown, RD_WIDTH * 4);
    show(screen);
}

/* shown while a derived session runs its source to open, and in a long seek of a session or a replay (a jump past what
   has been played): the window stays alive and says how far along it is */
static void play_progress(uint32_t done, uint32_t total) {
    static uint32_t shown[RD_WIDTH * RD_HEIGHT];
    char line[48];

    if (host_is_headless()) {
        return;
    }
    SDL_PumpEvents();       /* the events stay queued for the main loop */
    memset(shown, 0, sizeof shown);
    snprintf(line, sizeof line, "LOADING %u%%", total > 0 ? (unsigned)((uint64_t)done * 100u / total) : 100u);
    menu_text(shown, RD_WIDTH, RD_HEIGHT, (RD_WIDTH - menu_text_width(line, 2)) / 2, RD_HEIGHT / 2 - 8, line,
              0xFFFFFFFFu, 2);
    SDL_UpdateTexture(screen, NULL, shown, RD_WIDTH * 4);
    show(screen);
}

static void present_net_ui(void) {
    static uint32_t shown[RD_WIDTH * RD_HEIGHT];
    read_frame();
    memcpy(shown, frame, sizeof shown);
    net_ui_draw_overlay(shown, RD_WIDTH, RD_HEIGHT);
    presented++;
    screenshot_buf(shown);
    SDL_UpdateTexture(screen, NULL, shown, RD_WIDTH * 4);
    show(screen);
}

/* broken at spaces into lines of cols characters; the y below it */
static int draw_wrapped(int x, int y, int cols, const char* text, uint32_t color) {
    char line[128];
    while (*text != 0) {
        int n = (int)strcspn(text, "\n"), cut = n;
        if (n > cols) {
            for (cut = cols; cut > 0 && text[cut] != ' '; cut--) {
            }
            cut = cut > 0 ? cut : cols;
        }
        snprintf(line, sizeof line, "%.*s", cut, text);
        menu_text(frame, RD_WIDTH, RD_HEIGHT, x, y, line, color, 1);
        y += 12;
        text += cut;
        text += *text == ' ' || *text == '\n';
    }
    return y;
}

/* what data is missing, until Enter finds it (1) or Escape quits (0) */
static int missing_screen(int argc, char** argv) {
    if (pick_message()[0] == 0 || getenv("MVC2_FRAMES") != NULL) {
        return 0;
    }
    if (!open_window()) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Marvel vs. Capcom 2", pick_message(), NULL);
        return 0;
    }
    SDL_SetWindowTitle(window, "Marvel vs. Capcom 2");
    for (;;) {
        SDL_Event e;
        int i, y;
        for (i = 0; i < RD_WIDTH * RD_HEIGHT; i++) {
            frame[i] = 0xFF101830u;
        }
        y = draw_wrapped(16, 16, 100, "MARVEL VS. CAPCOM 2", 0xFFFFE040u);
        y = draw_wrapped(16, y + 12, 100, pick_message(), 0xFFFFFFFFu);
        draw_wrapped(16, y + 12, 100, "ENTER: LOOK AGAIN    ESCAPE: QUIT", 0xFFA0A0A0u);
        SDL_UpdateTexture(screen, NULL, frame, RD_WIDTH * 4);
        show(screen);
        while (SDL_PollEvent(&e)) {
            if (window_key(&e)) {
                continue;
            }
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && key_sym(&e) == SDLK_ESCAPE)) {
                return 0;
            }
            if (e.type == SDL_EVENT_KEY_DOWN && (key_sym(&e) == SDLK_RETURN || key_sym(&e) == SDLK_KP_ENTER)) {
                if (pick_game(argc, argv)) {
                    SDL_SetWindowTitle(window, window_title());
                    return 1;
                }
                if (pick_message()[0] == 0) {
                    return 0;
                }
            }
        }
    }
}

void* host_try_malloc(size_t bytes) {
    return malloc(bytes);
}

void* host_try_calloc(size_t n, size_t size) {
    return calloc(n, size);
}

void host_out_of_memory(const char* what, size_t bytes) {
    char text[200];
    snprintf(text, sizeof text, "Out of memory: %s of %lu bytes failed.", what, (unsigned long)bytes);
    host_log("stopped: %s", text);
    if (getenv("MVC2_FRAMES") == NULL) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Marvel vs. Capcom 2", text, NULL);
    }
    exit(1);
}

static int has_arg(int argc, char** argv, const char* flag) {
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], flag) == 0) {
            return 1;
        }
    }
    return 0;
}

/* a command line holds an option starting with the prefix (--name or --name=value) */
static int has_arg_prefix(int argc, char** argv, const char* prefix) {
    int i;
    for (i = 1; i < argc; i++) {
        if (strncmp(argv[i], prefix, strlen(prefix)) == 0) {
            return 1;
        }
    }
    return 0;
}

static void shutdown_front(void) {
    training_dummy_shutdown();
    net_ui_shutdown();
    save_window();
    snd_close();
    sdl_audio_close();
    host_stub_report();
#ifdef MVC2_SDL3
    if (gpu) {
        SDL_DestroyRenderer(renderer);
        rd_gpu_quit();
        SDL_DestroyGPUDevice(gpu);
    }
#endif
    SDL_Quit();
}

int main(int argc, char** argv) {
    int quit = 0;
    int exit_rc = 0;
    long frames_left = getenv("MVC2_FRAMES") ? atol(getenv("MVC2_FRAMES")) : -1;

    if (uri_ipc_try_forward_cli(argc, argv)) {
        return 0;
    }

    if (frames_left < 0 && (has_arg(argc, argv, "--synctest") || getenv("MVC2_SYNCTEST") != NULL)) {
        frames_left = 1500;
    }

    test_run = frames_left >= 0 || getenv("MVC2_HEADLESS") != NULL || has_arg(argc, argv, "--headless") ||
               has_arg(argc, argv, "--savestate-check") || has_arg(argc, argv, "--patch-check") ||
               has_arg(argc, argv, "--training-check") || has_arg(argc, argv, "--dummy-check") ||
               has_arg(argc, argv, "--dummy-rec-check") || has_arg_prefix(argc, argv, "--measure-movelist") ||
               has_arg(argc, argv, "--movelist-check") || has_arg(argc, argv, "--display-check") ||
               has_arg(argc, argv, "--input-check") ||
               has_arg(argc, argv, "--session-check") || has_arg(argc, argv, "--session-verify") ||
               has_arg(argc, argv, "--replay-verify") || has_arg(argc, argv, "--takeover-test") ||
               has_arg(argc, argv, "--ui-smoke-test") ||
               has_arg(argc, argv, "--synctest") || getenv("MVC2_SYNCTEST") != NULL;
    hunting = test_run && hunt_init();

    if (!naomi_map_ram()) {
        fprintf(stderr, "could not map main RAM at %08X\n", NAOMI_RAM_BASE);
        return 1;
    }
    host_divzero_install();
    pace_init();
#ifdef MVC2_SDL3
    if (test_run) {
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | (test_run ? 0 : SDL_INIT_GAMEPAD))) {
#else
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | (test_run ? 0 : SDL_INIT_GAMECONTROLLER)) != 0) {
#endif
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (!pick_game(argc, argv) && !missing_screen(argc, argv)) {
        return 1;
    }
    rd_quality(config_get("render"));   /* MVC2_RDQUALITY overrides it */
#ifdef MVC2_SDL3
    view_settings();
#endif
    input_init();
    if (window == NULL && !open_window()) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    if (!test_run || getenv("MVC2_FL_AUDIO")) {
        sdl_audio_open();
    }
    host_keep_start();
    host_restart_hook = sdl_restart_hook;
    if (!test_run || has_arg(argc, argv, "--register-uri")) {
        uri_ipc_register_protocol();
    }
    uri_ipc_listen_start();
    net_ui_init();
    rd_begin_frame();
    if (cli_get_opt("patch") != NULL) {
        if (!patch_dll_activate(cli_get_opt("patch"))) {
            uri_ipc_listen_stop();
            shutdown_front();
            return 1;
        }
    }
    if (!start_game()) {
        uri_ipc_listen_stop();
        shutdown_front();
        return 1;
    }
    if (cli_has_flag("training")) {
        const HOST_PROGRAM* prog = board_program();
        if (prog == NULL || prog->training == NULL) {
            host_log("training: direct launch failed");
        } else if (!trsess_live_begin()) {
            /* no patch to boot through: train without recording */
            host_log("training: session recording is off (canonical boot through the patch failed)");
            if (!replay_boot_canonical_match(NULL, 1u, 0, MVC2R_START_FIGHT)) {
                host_log("training: direct launch failed");
            }
        }
    }
    if (cli_has_flag("savestate-check") || getenv("MVC2_SAVESTATE_TEST") != NULL) {
        int test_rc = savestate_run_self_test();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("patch-check")) {
        int test_rc = patch_dll_run_self_test();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("training-check")) {
        int test_rc = training_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("dummy-check")) {
        int test_rc = training_dummy_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_get_opt("measure-movelist") != NULL) {
        /* both --measure-movelist <jobs> <out> and --measure-movelist=<jobs> --measure-out=<out> */
        const char* out_path = cli_get_opt("measure-out") != NULL ? cli_get_opt("measure-out") : cli_get_opt_n("measure-movelist", 1);
        int test_rc = training_measure_run_cli(cli_get_opt("measure-movelist"), out_path);
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("dummy-rec-check")) {
        int test_rc = training_dummy_rec_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_get_opt("session-verify") != NULL) {
        int test_rc = trsess_verify_cli(cli_get_opt("session-verify"));
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("session-check")) {
        int test_rc = trsess_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("vs-names-check")) {
        int test_rc = vs_names_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("versus-rec-check")) {
        int test_rc = versus_rec_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("netplay-match-check")) {
        int test_rc = net_match_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("replay-chapter-check")) {
        int test_rc = replay_run_chapter_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("text-check")) {
        int test_rc = menu_text_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("display-check")) {
        int test_rc = training_displays_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("movelist-check")) {
        int test_rc = training_movelist_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("replay-store-check")) {
        int test_rc = replay_store_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("replay-sets-check")) {
        int test_rc = replay_run_sets_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("input-check")) {
        int test_rc = input_run_check_cli();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_get_opt("replay-verify") != NULL) {
        int test_rc = replay_run_verify_cli(cli_get_opt("replay-verify"));
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_get_opt("takeover-test") != NULL) {
        int test_rc = replay_run_takeover_test_cli(cli_get_opt("takeover-test"));
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    if (cli_has_flag("ui-smoke-test")) {
        int test_rc = net_ui_run_smoke_test();
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    {
        int gg_rc = ggpo_glue_init_from_cli();
        if (gg_rc < 0) {
            uri_ipc_listen_stop();
            shutdown_front();
            return 1;
        }
    }
    if (!ggpo_glue_is_active() && cli_get_opt("host-p2p") != NULL) {
        const char* hp = cli_get_opt("host-p2p");
        const char* seed_opt = cli_get_opt("match-seed");
        const char* delay_opt = cli_get_opt("delay");
        uint16_t port = hp[0] ? (uint16_t)atoi(hp) : 27111u;
        uint32_t seed = seed_opt ? (uint32_t)strtoul(seed_opt, NULL, 0) : 0u;
        int delay = delay_opt ? atoi(delay_opt) : 1;
        if (!net_ui_start_serverless_p2p_host(port, seed, delay)) {
            uri_ipc_listen_stop();
            shutdown_front();
            return 1;
        }
    }
    if (!ggpo_glue_is_active() && cli_get_opt("record") != NULL && test_run) {
        const char* seed_opt = cli_get_opt("seed");
        uint32_t seed = seed_opt ? (uint32_t)strtoul(seed_opt, NULL, 0) : 0x12345678u;
        int test_rc = replay_run_record_cli(cli_get_opt("record"), frames_left > 0 ? (int)frames_left : 900, seed);
        uri_ipc_listen_stop();
        shutdown_front();
        return test_rc;
    }
    pb_set_progress(play_progress);
    if (!ggpo_glue_is_active() && cli_get_opt("replay") != NULL) {
        if (!replay_session_open(cli_get_opt("replay"))) {
            uri_ipc_listen_stop();
            shutdown_front();
            return 1;
        }
    }
    if (!ggpo_glue_is_active() && cli_get_opt("play-session") != NULL) {
        if (!trplay_open(cli_get_opt("play-session"), play_progress)) {
            uri_ipc_listen_stop();
            shutdown_front();
            return 1;
        }
    }
    while (!quit) {
        SDL_Event e;
        char uri_buf[1024];
        net_ui_tick();
        if (uri_ipc_poll(uri_buf, sizeof uri_buf)) {
            host_log("URI_IPC RECEIVED uri=%s", uri_buf);
            net_ui_handle_join_uri(uri_buf);
        }
        while (SDL_PollEvent(&e)) {
            if (test_run) {
                quit |= e.type == SDL_EVENT_QUIT;
                continue;
            }
            input_event(&e);
            if (window_key(&e)) {
                continue;
            }
            if (training_note_active()) {
                /* the notes field takes every key and the text typed */
                if (e.type == SDL_EVENT_TEXT_INPUT) {
                    training_note_text(e.text.text);
                } else if (e.type == SDL_EVENT_KEY_DOWN) {
                    if (key_sym(&e) == SDLK_RETURN || key_sym(&e) == SDLK_KP_ENTER) {
                        training_note_commit();
                    } else if (key_sym(&e) == SDLK_ESCAPE) {
                        training_note_cancel();
                    } else if (key_sym(&e) == SDLK_BACKSPACE) {
                        training_note_backspace();
                    }
                }
                if (e.type == SDL_EVENT_QUIT) {
                    quit = 1;
                }
                continue;
            }
            if (vs_names_wants_text() && !menu_active() && !net_ui_is_open()) {
                /* a name box: the text typed, ENTER keeps, ESC closes unchanged, BACKSPACE deletes */
                SDL_Keycode k = e.type == SDL_EVENT_KEY_DOWN ? key_sym(&e) : 0;
                if (e.type == SDL_EVENT_TEXT_INPUT) {
                    vs_names_text(e.text.text);
                    continue;
                }
                if ((k == SDLK_RETURN || k == SDLK_KP_ENTER) && !e.key.repeat) {
                    vs_names_key(VS_NAMES_KEY_OK);
                    continue;
                }
                if (k == SDLK_ESCAPE && !e.key.repeat) {
                    vs_names_key(VS_NAMES_KEY_CANCEL);
                    continue;
                }
                if (k == SDLK_BACKSPACE) {
                    vs_names_key(VS_NAMES_KEY_DEL);
                    continue;
                }
            }
            if (!menu_active() && !net_ui_is_open() && e.type == SDL_EVENT_KEY_DOWN &&
                training_movelist_key(key_scancode(&e), key_ctrl(&e), e.key.repeat)) {
                continue;
            }
            if (!menu_active() && !net_ui_is_open() && e.type == SDL_EVENT_KEY_DOWN &&
                training_displays_key(key_scancode(&e), key_ctrl(&e), e.key.repeat)) {
                continue;
            }
            if (!trplay_active() && !replay_session_is_active() && !ggpo_glue_is_active() &&
                !menu_active() && !net_ui_is_open() && e.type == SDL_EVENT_KEY_DOWN &&
                training_dummy_key(key_scancode(&e), key_ctrl(&e), e.key.repeat)) {
                continue;
            }
            if (trplay_active() && !menu_active() && !net_ui_is_open() && e.type == SDL_EVENT_KEY_DOWN &&
                (!e.key.repeat || key_scancode(&e) == SDL_SCANCODE_PERIOD || key_scancode(&e) == SDL_SCANCODE_COMMA ||
                 key_scancode(&e) == SDL_SCANCODE_UP || key_scancode(&e) == SDL_SCANCODE_DOWN) &&
                trplay_key(key_scancode(&e))) {
                continue;
            }
            if (!trplay_active() && !menu_active() && !net_ui_is_open() && e.type == SDL_EVENT_KEY_DOWN &&
                !key_ctrl(&e) && (!e.key.repeat || key_scancode(&e) == SDL_SCANCODE_PERIOD)) {
                int tk = training_key(key_scancode(&e), input.player[0]);
                if (tk == TR_KEY_SAVED) {
                    read_frame();
                    training_slot_attach_shot(training_selected_slot(), frame);
                }
                if (tk != TR_KEY_NONE) {
                    continue;
                }
            }
            if (menu_active() && menu_event(&e)) {
                continue;
            }
            if (net_ui_event(&e) || menu_event(&e)) {
                continue;
            }
            if (e.type == SDL_EVENT_QUIT || (e.type == SDL_EVENT_KEY_DOWN && key_sym(&e) == SDLK_ESCAPE)) {
                quit = 1;
            }
            if (e.type == SDL_EVENT_KEY_DOWN && key_sym(&e) == SDLK_F9 && !e.key.repeat &&
                !trplay_active()) {
                switch_req = 1;
            }
        }
        {
            /* the text fields take typed text (and the IME's) while one is open */
            static int text_on;
            int want = training_note_active() ||
                       (!menu_active() && (net_ui_wants_text() || (!net_ui_is_open() && vs_names_wants_text())));
            if (want != text_on) {
                text_on = want;
                if (want) {
                    SDL_StartTextInput(window);
                } else {
                    SDL_StopTextInput(window);
                }
            }
        }
        if (test_run && menu_active()) {
            training_inject_keys(presented);
        }
        if (menu_active()) {
            present_menu();
            if (frames_left > 0 && --frames_left == 0) {
                quit = 1;
            }
            continue;
        }
        if (net_ui_is_open()) {
            present_net_ui();
            if (frames_left > 0 && --frames_left == 0) {
                quit = 1;
            }
            continue;
        }
        if (!trplay_active()) {     /* a playing session is the log's, not the training module's */
            training_tick();
        }
        if (test_run) {
            training_inject_keys(presented);
            trplay_inject_keys(presented);
        }
        {
            /* the notes hotkey's screenshot */
            char note_shot[300];
            if (training_note_shot_request(note_shot, sizeof note_shot)) {
                read_frame();
                save_bmp(note_shot, frame, RD_WIDTH, RD_HEIGHT);
            }
            training_note_finish_headless();
        }
        read_input();
        if (!trplay_active()) {
            training_filter_input(&input);
        }
        if (switch_req) {
            switch_req = 0;
            trsess_live_end();
            versus_rec_stop();
            if (!switch_game()) {
                quit = 1;
                continue;
            }
            SDL_SetWindowTitle(window, window_title());
            rd_begin_frame();
        }
        {
            Uint64 start = SDL_GetPerformanceCounter(), presenting = present_ticks;
            if (ggpo_glue_is_active()) {
                if (!ggpo_glue_step_frame(input.player[0], input.player[1])) {
                    quit = 1;
                } else {
                    char net_msg[96];
                    if (ggpo_glue_take_menu_return(net_msg, sizeof net_msg)) {
                        /* a netplay series from the netplay screen ended: the game starts again normally and the
                           screen opens, with why */
                        replay_boot_normal_menu();
                        net_ui_return_from_match(net_msg);
                    }
                }
            } else if (replay_session_is_active()) {
                /* headless, the step already ran the sound silently */
                pb_hold_pad(input.player[0] | input.player[1]);     /* Left or Right held: rewind or forward */
                replay_session_step_frame(net_pack_input(input.player[0]), net_pack_input(input.player[1]));
                if (!pb_ran()) {
                    present_still();        /* paused, or a slow tick: the frame again, at the display's pace */
                } else {
                    if (!host_is_headless() && !pb_sound_done()) {
                        sdl_audio_frame();
                    }
                }
            } else if (trplay_active()) {
                pb_hold_pad(input.player[0] | input.player[1]);     /* Left or Right held: rewind or forward */
                if (!pb_step(input.player[0], input.player[1])) {
                    present_still();
                } else {
                    if (!host_is_headless() && !pb_sound_done()) {
                        sdl_audio_frame();      /* at another rate or in a rewind the step ran the sound silently */
                    }
                }
            } else {
                training_run_pending_reset();
                if (training_gate_frame()) {
                    training_dummy_tick();
                    training_dummy_apply_p2_input(&input);
                    versus_rec_before_frame();      /* a local versus match from the menu: one replay per match */
                    trsess_rec_frame();
                    naomi_run_frame();
                    trsess_rec_frame_done();
                    versus_rec_after_frame();
                    if (host_is_headless() || training_slow()) {
                        sdl_audio_step_silent();
                    } else {
                        sdl_audio_frame();
                    }
                } else {
                    present_still();
                }
            }
            game_ticks += SDL_GetPerformanceCounter() - start - (present_ticks - presenting);
            if (getenv("MVC2_FRAMELOG")) {
                static FILE* f;
                static uint32_t last_hash;
                double ms = 1000.0 / (double)SDL_GetPerformanceFrequency();
                if (f == NULL) {
                    f = fopen(getenv("MVC2_FRAMELOG"), "w");
                    fprintf(f, "frame game_ms draw_ms gd_ms gd_kb sync req open tex_calls conv conv_ms same hash wall_ms\n");
                }
                fprintf(f, "%u %.3f %.3f %.3f %u %u %u %u %u %u %.3f %d %08X %.3f\n", presented,
                        (double)(SDL_GetPerformanceCounter() - start - (present_ticks - presenting)) * ms,
                        (double)fl_draw * ms, fl.gd_ns / 1e6, fl.gd_bytes >> 10, fl.gd_sync, fl.gd_req, fl.gd_open,
                        fl.tex_calls, fl.tex_conv, fl.conv_ns / 1e6, fl_hash == last_hash, fl_hash, (double)SDL_GetPerformanceCounter() * ms);
                last_hash = fl_hash;
                memset(&fl, 0, sizeof fl);
            }
        }
        {
            static uint32_t p2p_wait_start = 0;
            if (frames_left > 0 && net_ui_is_p2p_hosting()) {
                if (p2p_wait_start == 0) {
                    p2p_wait_start = (uint32_t)SDL_GetTicks();
                } else if ((uint32_t)SDL_GetTicks() - p2p_wait_start > 20000u) {
                    host_log("serverless p2p host wait timed out after 20s");
                    quit = 1;
                    exit_rc = 1;
                }
            } else {
                p2p_wait_start = 0;
                if (frames_left > 0 && (!ggpo_glue_is_active() || ggpo_glue_is_synchronized()) && --frames_left == 0) {
                    quit = 1;
                }
            }
            if (hunt_done) {
                quit = 1;
            }
        }
    }
    if (ggpo_glue_is_active()) {
        ggpo_glue_finish_and_log();
        exit_rc = ggpo_glue_exit_code();
    }
    trsess_live_end();
    versus_rec_stop();
    trplay_close();
    replay_session_close();
    uri_ipc_listen_stop();
    shutdown_front();
    return exit_rc;
}
