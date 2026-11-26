/* art_gdip: GDI+'s flat C interface for the C ports of the former tools/dm0c_netplay_art.ps1 (deleted after 8441df9)
 *   and of the former tools/sel_label_art.ps1 (deleted after 8441df9). See art_gdip.h.
 *
 * Each System.Drawing call of the former scripts maps to the GDI+ function its .NET code calls, with .NET's arguments:
 *   (System.Drawing's first use)             GdiplusStartup with GdiplusStartupInputEx: version 2, parameters 0
 *   new Bitmap(w, h, Format32bppArgb)        GdipCreateBitmapFromScan0(w, h, 0, PixelFormat32bppARGB, NULL)
 *   Graphics.FromImage                       GdipGetImageGraphicsContext
 *   SmoothingMode, PixelOffsetMode,          GdipSetSmoothingMode, GdipSetPixelOffsetMode,
 *   InterpolationMode, TextRenderingHint     GdipSetInterpolationMode, GdipSetTextRenderingHint
 *   Clear(color)                             GdipGraphicsClear
 *   new FontFamily(name)                     GdipCreateFontFamilyFromName(name, NULL)
 *   new Font(name, size, style, unit)        GdipCreateFontFamilyFromName, GdipCreateFont
 *   StringFormat.GenericTypographic          GdipStringFormatGetGenericTypographic
 *   StringFormat.FormatFlags                 GdipGetStringFormatFlags, GdipSetStringFormatFlags
 *   new GraphicsPath()                       GdipCreatePath(FillModeAlternate)
 *   AddString(s, fam, style, em, pt, fmt)    GdipAddPathString with the rectangle (pt.X, pt.Y, 0, 0)
 *   AddPolygon, AddEllipse, AddRectangle,    GdipAddPathPolygon, GdipAddPathEllipse, GdipAddPathRectangle,
 *   AddArc, AddPath(p, false)                GdipAddPathArc, GdipAddPathPath(FALSE)
 *   FillMode = Winding                       GdipSetPathFillMode(FillModeWinding)
 *   Widen(pen)                               GdipWidenPath(path, pen, NULL, 2/3), .NET's flatness for Widen
 *   GetBounds()                              GdipGetPathWorldBounds(path, rect, NULL, NULL)
 *   Clone()                                  GdipClonePath
 *   new Pen(color, width)                    GdipCreatePen1(color, width, UnitWorld)
 *   LineJoin = Round                         GdipSetPenLineJoin(LineJoinRound)
 *   new SolidBrush(color), Brushes.X         GdipCreateSolidFill
 *   new LinearGradientBrush(rect, c1, c2, m) GdipCreateLineBrushFromRect(rect, c1, c2, m, WrapModeTile)
 *   InterpolationColors = blend              GdipSetLinePresetBlend
 *   DrawPath, FillPath                       GdipDrawPath, GdipFillPath
 *   DrawImage(img, x, y, w, h)               GdipDrawImageRectI
 *   DrawImage(img, x, y)                     GdipDrawImageI
 *   TranslateTransform(dx, dy)               GdipTranslateWorldTransform(dx, dy, MatrixOrderPrepend)
 *   MeasureString(s, font, width, fmt)       GdipMeasureString with the layout (0, 0, width, 999999)
 *   GetPixel, SetPixel                       GdipBitmapGetPixel, GdipBitmapSetPixel
 *   Bitmap.Save(file)                        GdipSaveImageToFile with the PNG encoder (a memory bitmap has no encoder
 *                                            of its own, so .NET falls back to PNG)
 * PowerShell's [Math]::Round and [int] casts round half to even: nearbyint in the default rounding mode. */
#include <windows.h>
#include <gdiplus.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "art_gdip.h"
#include "util.h"

/* [Math]::PI */
#define ART_PI 3.14159265358979323846

/* ---- GDI+ plumbing ---- */

static void gp_check(GpStatus st, const char *fn)
{
    if (st != Ok) util_die("%s failed with GDI+ status %d", fn, (int)st);
}
#define GP(fn, ...) gp_check(fn(__VA_ARGS__), #fn)

static ULONG_PTR gp_token;
static int gp_refs;

/* GDI+'s GdiplusStartupInputEx (gdiplusinit.h of the Windows SDK; the mingw headers lack it): the input of version 1 and
 * the startup parameters. */
typedef struct {
    GdiplusStartupInput base;
    INT startup_parameters;
} ArtStartupInputEx;

/* GdiplusStartup as .NET 11's System.Drawing calls it (GdiPlusInitialization.Init with GdiplusStartupInputEx.GetDefault()):
 * version 2, no debug callback, the background thread and the external codecs kept, startup parameters 0, no output. The
 * version matters: with version 1 the high-quality bicubic shrink rounds some colours one lower than the former scripts
 * did. */
static void gp_start(void)
{
    if (gp_refs++ == 0) {
        ArtStartupInputEx in;
        memset(&in, 0, sizeof in);
        in.base.GdiplusVersion = 2;
        in.startup_parameters = 0;
        GP(GdiplusStartup, &gp_token, &in.base, NULL);
    }
}

static void gp_stop(void)
{
    if (--gp_refs == 0) GdiplusShutdown(gp_token);
}

/* A path in the ANSI code page, as the C runtime's fopen reads it, made wide for GDI+. Malloc'ed. */
static wchar_t *widen_path(const char *s)
{
    int n = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) util_die("cannot convert the path %s", s);
    w = util_xmalloc((size_t)n * sizeof *w);
    MultiByteToWideChar(CP_ACP, 0, s, -1, w, n);
    return w;
}

/* new Bitmap(w, h, PixelFormat.Format32bppArgb) */
static GpBitmap *new_bitmap(int w, int h)
{
    GpBitmap *b = NULL;
    GP(GdipCreateBitmapFromScan0, w, h, 0, PixelFormat32bppARGB, NULL, &b);
    return b;
}

static GpGraphics *graphics_of(GpBitmap *b)
{
    GpGraphics *g = NULL;
    GP(GdipGetImageGraphicsContext, (GpImage *)b, &g);
    return g;
}

static ARGB get_pixel(GpBitmap *b, int x, int y)
{
    ARGB c = 0;
    GP(GdipBitmapGetPixel, b, x, y, &c);
    return c;
}

#define ARGB_A(c) ((int)(((c) >> 24) & 0xff))
#define ARGB_R(c) ((int)(((c) >> 16) & 0xff))
#define ARGB_G(c) ((int)(((c) >> 8) & 0xff))
#define ARGB_B(c) ((int)((c) & 0xff))
#define MAKE_ARGB(a, r, g, b) (((ARGB)(a) << 24) | ((ARGB)(r) << 16) | ((ARGB)(g) << 8) | (ARGB)(b))

static GpBrush *solid(ARGB c)
{
    GpSolidFill *f = NULL;
    GP(GdipCreateSolidFill, c, &f);
    return (GpBrush *)f;
}

static void fill_path(GpGraphics *g, ARGB c, GpPath *p)
{
    GpBrush *br = solid(c);
    GP(GdipFillPath, g, br, p);
    GP(GdipDeleteBrush, br);
}

/* Image.Save(file) of a memory bitmap: .NET finds no encoder for MemoryBmp and takes the PNG encoder. */
static void save_png(GpBitmap *b, const char *path)
{
    static const GUID png = {0xb96b3caf, 0x0728, 0x11d3, {0x9d, 0x7b, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    UINT num = 0, size = 0;
    ImageCodecInfo *codecs;
    const CLSID *clsid = NULL;
    wchar_t *wpath;
    GP(GdipGetImageEncodersSize, &num, &size);
    codecs = util_xmalloc(size ? size : 1);
    GP(GdipGetImageEncoders, num, size, codecs);
    for (UINT i = 0; i < num; i++)
        if (!memcmp(&codecs[i].FormatID, &png, sizeof png)) {
            clsid = &codecs[i].Clsid;
            break;
        }
    if (!clsid) util_die("GDI+ has no PNG encoder");
    wpath = widen_path(path);
    GP(GdipSaveImageToFile, (GpImage *)b, wpath, clsid, NULL);
    free(wpath);
    free(codecs);
}

/* The folder part of a path (Split-Path -Parent), malloc'ed; "" when it names no folder. */
static char *parent_dir(const char *path)
{
    const char *cut = NULL;
    for (const char *c = path; *c; c++)
        if (*c == '\\' || *c == '/') cut = c;
    if (!cut) return util_xstrdup("");
    if (cut == path || (cut == path + 2 && path[1] == ':')) return util_xstrndup(path, (size_t)(cut - path) + 1);
    return util_xstrndup(path, (size_t)(cut - path));
}

/* StringBuilder.Append(s + "`n") */
static void line(StrBuf *sb, const char *s)
{
    sb_puts(sb, s);
    sb_putc(sb, '\n');
}

/* The former scripts' byte lists: per bytes a line, a tab, then "0x%02x," joined by spaces. */
static void byte_lines(StrBuf *sb, const unsigned char *b, size_t n, size_t per)
{
    for (size_t i = 0; i < n; i += per) {
        size_t end = i + per < n ? i + per : n;
        sb_putc(sb, '\t');
        for (size_t k = i; k < end; k++) sb_printf(sb, k > i ? " 0x%02x," : "0x%02x,", b[k]);
        sb_putc(sb, '\n');
    }
}

bool art_gdip_has_family(const char *name)
{
    GpFontFamily *fam = NULL;
    wchar_t *w = widen_path(name);
    GpStatus st;
    gp_start();
    st = GdipCreateFontFamilyFromName(w, NULL, &fam);
    if (st == Ok) GdipDeleteFontFamily(fam);
    gp_stop();
    free(w);
    return st == Ok;
}

/* ---- dm0c_netplay_art: the former tools/dm0c_netplay_art.ps1 (deleted after 8441df9) ---- */

#define RING_W 112
#define RING_H 24
#define DESC_W 240
#define DESC_H 22
#define DESC_SUPER 4

char *art_gdip_find_disc(const char *root)
{
    static const char *const cands[] = {"ports/build-dist/disc", "ports/dist/disc", "disc"};
    for (size_t i = 0; i < sizeof cands / sizeof cands[0]; i++) {
        char *dir = util_path_join(root, cands[i]);
        char *probe = util_path_join(dir, "DM0CPOL.BIN");
        bool ok = util_file_exists(probe);
        free(probe);
        if (ok) return dir;
        free(dir);
    }
    return NULL;
}

/* Spread: the bits of v moved to the even places (the twiddled order of a texture). */
static uint32_t spread(int v)
{
    uint32_t r = 0;
    for (int k = 0; (v >> k) > 0; k++) r |= (uint32_t)((v >> k) & 1) << (2 * k);
    return r;
}

typedef struct {
    const unsigned char *tex;
    size_t tex_len;
    int64_t off6;
    uint32_t tw_col[256], tw_row[256];
} Thd6;

static bool thd6_get(const Thd6 *t, int x, int uy, uint16_t *out)
{
    int64_t at = t->off6 + ((int64_t)t->tw_col[x] + t->tw_row[255 - uy]) * 2;
    if (at < 0 || at + 2 > (int64_t)t->tex_len) return false;
    *out = (uint16_t)(t->tex[at] | (t->tex[at + 1] << 8));
    return true;
}

static uint32_t rd32(const unsigned char *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/* Render-DescLine: the text drawn 4 times larger with a white edge, shrunk to 240 x 22, then (a4 << 4) | l4 per texel. */
static unsigned char *render_desc_line(const wchar_t *text, GpBitmap **small_out)
{
    const int bw = DESC_W * DESC_SUPER, bh = DESC_H * DESC_SUPER;
    GpBitmap *b = new_bitmap(bw, bh), *sm;
    GpGraphics *g = graphics_of(b), *gs;
    GpFontFamily *fam = NULL;
    GpStringFormat *fmt = NULL;
    GpPath *path = NULL;
    GpPen *pen = NULL;
    RectF at;
    unsigned char *bytes;

    GP(GdipSetSmoothingMode, g, SmoothingModeAntiAlias);
    GP(GdipSetPixelOffsetMode, g, PixelOffsetModeHighQuality);
    GP(GdipGraphicsClear, g, MAKE_ARGB(0, 255, 255, 255));

    GP(GdipCreateFontFamilyFromName, L"Arial", NULL, &fam);
    GP(GdipStringFormatGetGenericTypographic, &fmt);
    GP(GdipCreatePath, FillModeAlternate, &path);
    at.X = (float)(3 * DESC_SUPER);
    at.Y = (float)(1.5 * DESC_SUPER);
    at.Width = 0;
    at.Height = 0;
    GP(GdipAddPathString, path, text, (INT)wcslen(text), fam, FontStyleBold, (float)(15.5 * DESC_SUPER), &at, fmt);

    GP(GdipCreatePen1, MAKE_ARGB(255, 255, 255, 255), (float)(4.2 * DESC_SUPER), UnitWorld, &pen);
    GP(GdipSetPenLineJoin, pen, LineJoinRound);
    GP(GdipDrawPath, g, pen, path);
    fill_path(g, MAKE_ARGB(255, 255, 255, 255), path);
    fill_path(g, MAKE_ARGB(255, 0, 0, 0), path);
    GP(GdipDeletePen, pen);
    GP(GdipDeletePath, path);
    GP(GdipDeleteFontFamily, fam);
    GP(GdipDeleteGraphics, g);

    sm = new_bitmap(DESC_W, DESC_H);
    gs = graphics_of(sm);
    GP(GdipSetInterpolationMode, gs, InterpolationModeHighQualityBicubic);
    GP(GdipSetPixelOffsetMode, gs, PixelOffsetModeHighQuality);
    GP(GdipDrawImageRectI, gs, (GpImage *)b, 0, 0, DESC_W, DESC_H);
    GP(GdipDeleteGraphics, gs);
    GP(GdipDisposeImage, (GpImage *)b);

    bytes = util_xmalloc(DESC_W * DESC_H);
    for (int y = 0; y < DESC_H; y++)
        for (int x = 0; x < DESC_W; x++) {
            ARGB px = get_pixel(sm, x, y);
            int a4 = (int)nearbyint(ARGB_A(px) / 17.0), l4;
            if (a4 > 15) a4 = 15;
            if (a4 == 0) {
                l4 = 15; /* 0x0F -> 0x0FFF transparent white to prevent dark bilinear halos */
            } else {
                double lum = (ARGB_R(px) + ARGB_G(px) + ARGB_B(px)) / 3.0;
                l4 = (int)nearbyint(lum / 17.0);
                if (l4 > 15) l4 = 15;
            }
            bytes[y * DESC_W + x] = (unsigned char)((a4 << 4) | l4);
        }
    *small_out = sm;
    return bytes;
}

/* The former script's preview: the ring tinted and doubled at (48, 16), the two lines at (40, 96) and (40, 124), on a
 * grey. */
static void dm0c_preview(const char *preview, const unsigned char *ring, GpBitmap *d1, GpBitmap *d2)
{
    GpBitmap *prev = new_bitmap(320, 180);
    GpGraphics *pg = graphics_of(prev);
    char *dir;
    GP(GdipGraphicsClear, pg, MAKE_ARGB(255, 165, 175, 195));
    for (int y = 0; y < RING_H; y++)
        for (int x = 0; x < RING_W; x++) {
            int b = ring[y * RING_W + x];
            int a = ((b >> 4) & 15) * 17, l = (b & 15) * 17;
            double t = x / (double)RING_W;
            int tr = 255, tg = (int)nearbyint(100 + 50 * t), tb = 0;
            double r = (double)(l * tr) / 255, gg = (double)(l * tg) / 255, bl = (double)(l * tb) / 255;
            for (int zy = 0; zy < 2; zy++)
                for (int zx = 0; zx < 2; zx++) {
                    int px = 48 + x * 2 + zx, py = 16 + y * 2 + zy;
                    ARGB bg = get_pixel(prev, px, py);
                    int o_r = (int)nearbyint((r * a + ARGB_R(bg) * (255 - a)) / 255);
                    int o_g = (int)nearbyint((gg * a + ARGB_G(bg) * (255 - a)) / 255);
                    int o_b = (int)nearbyint((bl * a + ARGB_B(bg) * (255 - a)) / 255);
                    GP(GdipBitmapSetPixel, prev, px, py, MAKE_ARGB(255, o_r, o_g, o_b));
                }
        }
    GP(GdipDrawImageI, pg, (GpImage *)d1, 40, 96);
    GP(GdipDrawImageI, pg, (GpImage *)d2, 40, 124);
    GP(GdipDeleteGraphics, pg);
    dir = parent_dir(preview);
    if (dir[0] && !util_mkdirs(dir)) util_die("cannot make the folder %s", dir);
    free(dir);
    save_png(prev, preview);
    GP(GdipDisposeImage, (GpImage *)prev);
}

char *art_gdip_dm0c_netplay(const char *disc_dir, const char *preview, char **err)
{
    char *pol_path = util_path_join(disc_dir, "DM0CPOL.BIN"), *tex_path = util_path_join(disc_dir, "DM0CTEX.BIN");
    unsigned char *pol = NULL, *tex = NULL;
    size_t pol_len = 0, tex_len = 0;
    Thd6 t = {0};
    uint16_t ring_raw[RING_W * RING_H];
    unsigned char ring[RING_W * RING_H];
    unsigned char *desc1, *desc2;
    GpBitmap *d1, *d2;
    int64_t base, thd6_off;
    StrBuf sb;
    bool ok = true;

    *err = NULL;
    if (util_file_exists(pol_path) && util_file_exists(tex_path)) {
        pol = util_read_bytes(pol_path, &pol_len);
        tex = util_read_bytes(tex_path, &tex_len);
    }
    free(pol_path);
    free(tex_path);
    if (!pol || !tex) {
        StrBuf e;
        sb_init(&e);
        sb_printf(&e, "Could not find DM0CPOL.BIN and DM0CTEX.BIN (checked '%s'). Pass -DiscDir <path>.", disc_dir);
        *err = sb_take(&e);
        free(pol);
        free(tex);
        return NULL;
    }

    /* the texture THD6: its address from the sixth texture header of DM0CPOL.BIN */
    if (pol_len < 12) ok = false;
    else {
        base = (int64_t)rd32(pol) - 16;
        thd6_off = ((int64_t)rd32(pol + 8) - base) + 6 * 16;
        if (thd6_off < 0 || thd6_off + 12 > (int64_t)pol_len) ok = false;
        else t.off6 = (int64_t)rd32(pol + thd6_off + 8) - 0x0cc00000;
    }
    t.tex = tex;
    t.tex_len = tex_len;
    for (int i = 0; i < 256; i++) {
        t.tw_col[i] = spread(i) << 1;
        t.tw_row[i] = spread(i);
    }

    /* ---- Ring Label: NETPLAY (112 x 24), copied from NETWORK ('NET') + DISPLAY ('PLAY') ---- */
    memset(ring_raw, 0, sizeof ring_raw);
    for (int dy = 0; ok && dy < RING_H; dy++)
        for (int dx = 2; ok && dx <= 46; dx++) ok = thd6_get(&t, dx, 96 + dy, &ring_raw[dy * RING_W + dx]);
    for (int dy = 0; ok && dy < RING_H; dy++)
        for (int sx = 37; ok && sx <= 97; sx++) ok = thd6_get(&t, sx, 144 + dy, &ring_raw[dy * RING_W + 49 + (sx - 37)]);
    if (!ok) {
        *err = util_xstrdup("DM0CPOL.BIN or DM0CTEX.BIN is too short for the texture THD6");
        free(pol);
        free(tex);
        return NULL;
    }
    /* clean 2-column black outline seam between 'T' (dx=46) and 'P' (dx=49) */
    for (int dy = 0; dy < RING_H; dy++)
        for (int dx = 47; dx <= 48; dx++) {
            bool near1 = false, near2 = false;
            for (int ny = dy - 2; ny <= dy + 2; ny++) {
                if (ny < 0 || ny >= RING_H) continue;
                for (int nx = dx - 2; nx <= dx + 2; nx++) {
                    int p, a4, r4;
                    if (nx == 47 || nx == 48) continue;
                    p = ring_raw[ny * RING_W + nx];
                    a4 = (p >> 12) & 15;
                    r4 = (p >> 8) & 15;
                    if (r4 >= 8 && a4 >= 8) {
                        int d = abs(ny - dy) + abs(nx - dx);
                        if (d <= 2) near1 = true;
                        if (d <= 3) near2 = true;
                    }
                }
            }
            ring_raw[dy * RING_W + dx] = near1 ? 0xF000 : near2 ? 0x9000 : 0x0000;
        }
    for (int i = 0; i < RING_W * RING_H; i++) {
        int p = ring_raw[i];
        int a4 = (p >> 12) & 15;
        int l4 = a4 == 0 ? 0 : (p >> 8) & 15;
        ring[i] = (unsigned char)((a4 << 4) | l4);
    }
    free(pol);
    free(tex);

    /* ---- Center Banner Description: two lines (240 x 22 each) ---- */
    gp_start();
    desc1 = render_desc_line(L"Play online rollback matches,", &d1);
    desc2 = render_desc_line(L"lobbies, rankings, and replays.", &d2);
    if (preview) dm0c_preview(preview, ring, d1, d2);
    GP(GdipDisposeImage, (GpImage *)d1);
    GP(GdipDisposeImage, (GpImage *)d2);
    gp_stop();

    /* ---- src/dc/dm0c_netplay_art.h ---- */
    sb_init(&sb);
    line(&sb, "/* The art of the Dreamcast main menu's Netplay item and banner description (dm0c_menu.c).");
    line(&sb, "   Written by tools/c/build/dm0c_netplay_art: change that program and run it again rather than "
              "editing this file. */");
    line(&sb, "#ifndef DM0C_NETPLAY_ART_H");
    line(&sb, "#define DM0C_NETPLAY_ART_H");
    line(&sb, "");
    sb_printf(&sb, "#define DM0C_NP_RING_W\t%d\n", RING_W);
    sb_printf(&sb, "#define DM0C_NP_RING_H\t%d\n", RING_H);
    sb_printf(&sb, "#define DM0C_NP_DESC_W\t%d\n", DESC_W);
    sb_printf(&sb, "#define DM0C_NP_DESC_H\t%d\n", DESC_H);
    line(&sb, "");
    line(&sb, "/* 1 byte per texel: (a4 << 4) | l4 (0x00 transparent black outside outline) */");
    line(&sb, "static const Uint8 dm0c_netplay_ring[DM0C_NP_RING_W * DM0C_NP_RING_H] = {");
    byte_lines(&sb, ring, sizeof ring, 24);
    line(&sb, "} ;");
    line(&sb, "");
    line(&sb, "/* 1 byte per texel: (a4 << 4) | l4 (0x0f transparent white outside outline) */");
    line(&sb, "static const Uint8 dm0c_netplay_desc1[DM0C_NP_DESC_W * DM0C_NP_DESC_H] = {");
    byte_lines(&sb, desc1, DESC_W * DESC_H, 24);
    line(&sb, "} ;");
    line(&sb, "");
    line(&sb, "static const Uint8 dm0c_netplay_desc2[DM0C_NP_DESC_W * DM0C_NP_DESC_H] = {");
    byte_lines(&sb, desc2, DESC_W * DESC_H, 24);
    line(&sb, "} ;");
    line(&sb, "");
    line(&sb, "#endif");
    free(desc1);
    free(desc2);
    return sb_take(&sb);
}

/* ---- sel_label_art: the former tools/sel_label_art.ps1 (deleted after 8441df9) ---- */

#define ICON_SIZE 64
#define SUPER 4
#define NTYPES 13
#define FONT_PX 40

static const char *const TYPES[NTYPES] = {"Projectile", "Ground", "Expansion", "Dash", "Anti-air", "Variety", "Throw",
                                          "Air Throw", "Heal", "Enhance", "Capture", "Launcher", "Balance"};

/* New-Canvas: a bitmap and its graphics, anti-aliased, high-quality pixel offset, cleared to Color.Transparent. */
static GpGraphics *new_canvas(int w, int h, GpBitmap **b)
{
    GpGraphics *g;
    *b = new_bitmap(w, h);
    g = graphics_of(*b);
    GP(GdipSetSmoothingMode, g, SmoothingModeAntiAlias);
    GP(GdipSetPixelOffsetMode, g, PixelOffsetModeHighQuality);
    GP(GdipGraphicsClear, g, MAKE_ARGB(0, 255, 255, 255));
    return g;
}

/* P: a point in 64ths, scaled to the big canvas. */
static PointF pt(double x, double y)
{
    PointF p;
    p.X = (float)(x * SUPER);
    p.Y = (float)(y * SUPER);
    return p;
}

static ARGB grey(int l)
{
    return MAKE_ARGB(255, l * 17, l * 17, l * 17);
}

static GpPath *new_path(void)
{
    GpPath *p = NULL;
    GP(GdipCreatePath, FillModeAlternate, &p);
    return p;
}

/* Poly: a closed path of points in 64ths (n values, x and y in turn). */
static GpPath *poly(const double *xy, int n)
{
    GpPath *p = new_path();
    PointF pts[16];
    if (n / 2 > 16) util_die("poly: too many points");
    for (int i = 0; i < n; i += 2) pts[i / 2] = pt(xy[i], xy[i + 1]);
    GP(GdipAddPathPolygon, p, pts, n / 2);
    return p;
}
#define POLY(...) poly((const double[]){__VA_ARGS__}, (int)(sizeof((const double[]){__VA_ARGS__}) / sizeof(double)))

static GpPath *circle(double cx, double cy, double r)
{
    GpPath *p = new_path();
    GP(GdipAddPathEllipse, p, (float)((cx - r) * SUPER), (float)((cy - r) * SUPER), (float)(2 * r * SUPER),
       (float)(2 * r * SUPER));
    return p;
}

static GpPath *rect(double x, double y, double w, double h)
{
    GpPath *p = new_path();
    GP(GdipAddPathRectangle, p, (float)(x * SUPER), (float)(y * SUPER), (float)(w * SUPER), (float)(h * SUPER));
    return p;
}

/* GraphicsPath.Widen(pen): .NET passes no matrix and the flatness 2/3. */
static void widen(GpPath *p, GpPen *pen)
{
    GP(GdipWidenPath, p, pen, NULL, (float)2.0 / (float)3.0);
}

/* ArcArrow: a thick arc with an arrowhead at its end, angles in degrees (0 = right, clockwise). */
static GpPath *arc_arrow(double cx, double cy, double r, double from, double sweep, double thick, double head)
{
    GpPath *p = new_path();
    GpPen *pen = NULL;
    double end, ex, ey, dir, nx, ny;
    PointF tri[3];
    GP(GdipCreatePen1, MAKE_ARGB(255, 255, 255, 255), (float)(thick * SUPER), UnitWorld, &pen);
    GP(GdipAddPathArc, p, (float)((cx - r) * SUPER), (float)((cy - r) * SUPER), (float)(2 * r * SUPER),
       (float)(2 * r * SUPER), (float)from, (float)sweep);
    widen(p, pen);
    end = (from + sweep) * ART_PI / 180;
    ex = cx + r * cos(end);
    ey = cy + r * sin(end);
    dir = end + (sweep > 0 ? 1 : sweep < 0 ? -1 : 0) * ART_PI / 2; /* the way the arc runs at its end */
    nx = cos(dir);
    ny = sin(dir);
    tri[0] = pt(ex + nx * head, ey + ny * head);
    tri[1] = pt(ex - ny * head, ey + nx * head);
    tri[2] = pt(ex + ny * head, ey - nx * head);
    GP(GdipAddPathPolygon, p, tri, 3);
    GP(GdipDeletePen, pen);
    return p;
}

/* Arrow: an arrow from (x0, y0) to (x1, y1). */
static GpPath *arrow(double x0, double y0, double x1, double y1, double thick, double head, double headw)
{
    double dx = x1 - x0, dy = y1 - y0, len = sqrt(dx * dx + dy * dy);
    double ux = dx / len, uy = dy / len, nx = -uy, ny = ux;
    double bx = x1 - ux * head, by = y1 - uy * head;
    double t = thick / 2;
    return POLY(x0 + nx * t, y0 + ny * t, bx + nx * t, by + ny * t, bx + nx * headw, by + ny * headw, x1, y1,
                bx - nx * headw, by - ny * headw, bx - nx * t, by - ny * t, x0 - nx * t, y0 - ny * t);
}

/* Join-Paths: the paths added one after another to a new path that fills by winding. The parts are freed. */
static GpPath *join_paths(GpPath **list, int n)
{
    GpPath *p = new_path();
    GP(GdipSetPathFillMode, p, FillModeWinding);
    for (int i = 0; i < n; i++) {
        GP(GdipAddPathPath, p, list[i], FALSE);
        GP(GdipDeletePath, list[i]);
    }
    return p;
}
#define JOIN(...) join_paths((GpPath *[]){__VA_ARGS__}, (int)(sizeof((GpPath *[]){__VA_ARGS__}) / sizeof(GpPath *)))

/* Glyph: each type's symbol, inside the badge (about 14..50 across, 16..48 down). */
static GpPath *glyph(int t)
{
    switch (t) {
    case 0: /* projectile: a shot and its trail */
        return JOIN(circle(40, 32, 10), POLY(18, 24, 34, 27, 34, 31, 18, 29), POLY(13, 30.5, 32, 30.5, 32, 34.5, 13, 34.5),
                    POLY(18, 36, 34, 34, 34, 38, 18, 40));
    case 1: /* ground: along the floor */
        return JOIN(arrow(14, 34, 51, 34, 7, 11, 10), rect(13, 42, 38, 4));
    case 2: { /* expansion: a burst */
        GpPath *l[9];
        for (int i = 0; i < 8; i++) {
            double a = i * ART_PI / 4, c = cos(a), s = sin(a);
            l[i] = POLY(32 + c * 19, 32 + s * 19, 32 - s * 4.5, 32 + c * 4.5, 32 + s * 4.5, 32 - c * 4.5);
        }
        l[8] = circle(32, 32, 7);
        return join_paths(l, 9);
    }
    case 3: /* dash: two chevrons */
        return JOIN(POLY(14, 18, 25, 18, 37, 32, 25, 46, 14, 46, 26, 32), POLY(29, 18, 40, 18, 52, 32, 40, 46, 29, 46, 41, 32));
    case 4: /* anti-air: up and forward */
        return arrow(17, 47, 47, 17, 8, 14, 11);
    case 5: /* variety: mixed shapes */
        return JOIN(circle(23, 25, 7.5), POLY(41, 15, 50, 31, 32, 31), rect(17, 35, 13, 13), POLY(41, 34, 49, 42, 41, 50, 33, 42));
    case 6: /* throw: a turn over */
        return arc_arrow(32, 33, 13, 200, 280, 7, 8.5);
    case 7: /* air throw: a turn, up high */
        return JOIN(arc_arrow(32, 36, 11, 200, 280, 6, 7.5), POLY(32, 12, 40, 21, 24, 21));
    case 8: /* heal: a cross */
        return JOIN(rect(27, 15, 10, 34), rect(15, 27, 34, 10));
    case 9: /* enhance: a bolt */
        return POLY(37, 12, 21, 35, 31, 35, 26, 52, 44, 27, 34, 27, 41, 12);
    case 10: { /* capture: a sight */
        GpPath *ring = new_path();
        GpPen *pen = NULL;
        GP(GdipAddPathEllipse, ring, (float)(17 * SUPER), (float)(17 * SUPER), (float)(30 * SUPER), (float)(30 * SUPER));
        GP(GdipCreatePen1, MAKE_ARGB(255, 255, 255, 255), (float)(5 * SUPER), UnitWorld, &pen);
        widen(ring, pen);
        GP(GdipDeletePen, pen);
        return JOIN(ring, rect(30, 10, 4, 11), rect(30, 43, 4, 11), rect(10, 30, 11, 4), rect(43, 30, 11, 4), circle(32, 32, 4));
    }
    case 11: /* launcher: straight up */
        return JOIN(arrow(32, 46, 32, 11, 9, 14, 12), rect(17, 46, 30, 5));
    case 12: /* balance: scales */
        return JOIN(POLY(32, 19, 39, 47, 25, 47), rect(12, 18, 40, 4.5), rect(15, 21, 2.5, 11), rect(47, 21, 2.5, 11),
                    POLY(9, 31, 23, 31, 21, 36, 16, 38, 11, 36), POLY(41, 31, 55, 31, 53, 36, 48, 38, 43, 36));
    default:
        util_die("glyph: no type %d", t);
    }
}

/* Badge: a hexagon pointed at the sides, as the pillars are. */
static GpPath *badge(double inset)
{
    double w = 30 - inset, h = 26 - inset, k = 13 - inset * 0.5;
    return POLY(32 - w, 32, 32 - w + k, 32 - h, 32 + w - k, 32 - h, 32 + w, 32, 32 + w - k, 32 + h, 32 - w + k, 32 + h);
}

/* Draw-Icon: the badge (a black rim, a white rim, the face shaded top to bottom) and the glyph with a black edge, drawn at
 * 256 x 256 and shrunk to 64 x 64. */
static GpBitmap *draw_icon(int t)
{
    GpBitmap *b, *small;
    GpGraphics *g = new_canvas(ICON_SIZE * SUPER, ICON_SIZE * SUPER, &b), *gs;
    GpPath *p, *face, *gl, *edge = NULL;
    RectF bounds;
    GpLineGradient *grad = NULL;
    ARGB colors[4];
    REAL positions[4];
    GpPen *pen = NULL;

    p = badge(0);
    fill_path(g, grey(0), p);
    GP(GdipDeletePath, p);
    p = badge(2.5);
    fill_path(g, grey(14), p);
    GP(GdipDeletePath, p);
    face = badge(4);
    GP(GdipGetPathWorldBounds, face, &bounds, NULL, NULL);
    GP(GdipCreateLineBrushFromRect, &bounds, grey(11), grey(6), LinearGradientModeVertical, WrapModeTile, &grad);
    colors[0] = grey(11);
    colors[1] = grey(9);
    colors[2] = grey(7);
    colors[3] = grey(6);
    positions[0] = (float)0;
    positions[1] = (float)0.48;
    positions[2] = (float)0.52;
    positions[3] = (float)1;
    GP(GdipSetLinePresetBlend, grad, colors, positions, 4);
    GP(GdipFillPath, g, (GpBrush *)grad, face);
    GP(GdipDeleteBrush, (GpBrush *)grad);
    GP(GdipDeletePath, face);

    gl = glyph(t);
    GP(GdipClonePath, gl, &edge);
    GP(GdipCreatePen1, grey(0), (float)(5 * SUPER), UnitWorld, &pen);
    GP(GdipSetPenLineJoin, pen, LineJoinRound);
    GP(GdipDrawPath, g, pen, edge);
    fill_path(g, grey(0), edge);
    fill_path(g, grey(15), gl);
    GP(GdipDeletePen, pen);
    GP(GdipDeletePath, edge);
    GP(GdipDeletePath, gl);
    GP(GdipDeleteGraphics, g);

    small = new_bitmap(ICON_SIZE, ICON_SIZE);
    gs = graphics_of(small);
    GP(GdipSetInterpolationMode, gs, InterpolationModeHighQualityBicubic);
    GP(GdipSetPixelOffsetMode, gs, PixelOffsetModeHighQuality);
    GP(GdipDrawImageRectI, gs, (GpImage *)b, 0, 0, ICON_SIZE, ICON_SIZE);
    GP(GdipDeleteGraphics, gs);
    GP(GdipDisposeImage, (GpImage *)b);
    return small;
}

typedef struct {
    int left, width;
    double advance;
    unsigned char *bits;
} FontGlyph;

void art_gdip_sel_label(const char *preview, char **c_text, char **h_text)
{
    const int style = FontStyleBold | FontStyleItalic;
    GpFontFamily *fam = NULL;
    GpFont *font = NULL;
    GpStringFormat *fmt = NULL;
    INT flags0 = 0;
    UINT16 em = 0, cell_ascent = 0, cell_descent = 0;
    double ascent, descent;
    int glyph_h;
    GpBitmap *tmp;
    GpGraphics *tg;
    FontGlyph glyphs[95];
    unsigned char icons[NTYPES][ICON_SIZE * ICON_SIZE];
    char *prev_dir = preview ? parent_dir(preview) : NULL;
    StrBuf sb;
    double ofs;
    unsigned char *all;
    size_t nall = 0;

    gp_start();

    /* ---- the font ---- */
    GP(GdipCreateFontFamilyFromName, L"Arial", NULL, &fam);
    GP(GdipCreateFont, fam, (float)FONT_PX, style, UnitPixel, &font);
    GP(GdipGetEmHeight, fam, style, &em);
    GP(GdipGetCellAscent, fam, style, &cell_ascent);
    GP(GdipGetCellDescent, fam, style, &cell_descent);
    ascent = ceil((double)(FONT_PX * cell_ascent) / em);
    descent = ceil((double)(FONT_PX * cell_descent) / em);
    glyph_h = (int)(ascent + descent);
    /* StringFormat.GenericTypographic is GDI+'s one shared format: the former script set MeasureTrailingSpaces on it,
     * and this puts the old flags back at the end so a later caller in this process gets the format unchanged. */
    GP(GdipStringFormatGetGenericTypographic, &fmt);
    GP(GdipGetStringFormatFlags, fmt, &flags0);
    GP(GdipSetStringFormatFlags, fmt, flags0 | StringFormatFlagsMeasureTrailingSpaces);
    tg = new_canvas(8, 8, &tmp);
    GP(GdipSetTextRenderingHint, tg, TextRenderingHintAntiAlias);

    for (int c = 32; c < 127; c++) {
        FontGlyph *fg = &glyphs[c - 32];
        WCHAR ch[2] = {(WCHAR)c, 0};
        RectF layout = {0, 0, 1000, 999999}, box = {0, 0, 0, 0}, at = {0, 0, 0, 0}, bd;
        INT fitted = 0, lines = 0;
        GpPath *path = new_path();
        int left, w;
        GP(GdipMeasureString, tg, ch, 1, font, &layout, fmt, &box, &fitted, &lines);
        GP(GdipAddPathString, path, ch, 1, fam, style, (float)FONT_PX, &at, fmt);
        GP(GdipGetPathWorldBounds, path, &bd, NULL, NULL);
        if (bd.Width <= 0) {
            left = 0;
            w = 0;
        } else {
            float right = bd.X + bd.Width; /* RectangleF.Right, a float sum */
            left = (int)floor(bd.X) - 1;
            w = (int)ceil(right) + 1 - left;
        }
        fg->bits = util_xcalloc((size_t)(w * glyph_h > 1 ? w * glyph_h : 1), 1);
        if (w > 0) {
            GpBitmap *gb;
            GpGraphics *gg = new_canvas(w, glyph_h, &gb);
            GP(GdipTranslateWorldTransform, gg, (float)(-left), 0, MatrixOrderPrepend);
            fill_path(gg, MAKE_ARGB(255, 255, 255, 255), path);
            GP(GdipDeleteGraphics, gg);
            for (int y = 0; y < glyph_h; y++)
                for (int x = 0; x < w; x++) fg->bits[y * w + x] = (unsigned char)nearbyint(ARGB_A(get_pixel(gb, x, y)) / 17.0);
            GP(GdipDisposeImage, (GpImage *)gb);
        }
        GP(GdipDeletePath, path);
        fg->left = left;
        fg->width = w;
        fg->advance = nearbyint((double)box.Width * 4);
    }
    GP(GdipDeleteGraphics, tg);
    GP(GdipDisposeImage, (GpImage *)tmp);
    GP(GdipSetStringFormatFlags, fmt, flags0);
    GP(GdipDeleteFont, font);
    GP(GdipDeleteFontFamily, fam);

    /* ---- the icons ---- */
    for (int t = 0; t < NTYPES; t++) {
        GpBitmap *bmp = draw_icon(t);
        for (int y = 0; y < ICON_SIZE; y++)
            for (int x = 0; x < ICON_SIZE; x++) {
                ARGB p = get_pixel(bmp, x, y);
                int a = (int)nearbyint(ARGB_A(p) / 17.0);
                int l = ARGB_A(p) > 0 ? (int)nearbyint(ARGB_R(p) / 17.0) : 0;
                icons[t][y * ICON_SIZE + x] = (unsigned char)((a << 4) | l);
            }
        if (preview) {
            StrBuf name;
            char *path;
            sb_init(&name);
            sb_printf(&name, "icon_%d.png", t);
            path = prev_dir[0] ? util_path_join(prev_dir, name.s) : util_xstrdup(name.s);
            save_png(bmp, path);
            free(path);
            sb_free(&name);
        }
        GP(GdipDisposeImage, (GpImage *)bmp);
    }
    gp_stop();
    free(prev_dir);

    /* ---- the C file ---- */
    sb_init(&sb);
    line(&sb, "/* The art of the select screen's assist pillar labels (sel_label.c). "
              "Written by tools/c/build/sel_label_art:");
    line(&sb, "   change that program and run it again rather than editing this file. */");
    line(&sb, "#include \"player.h\"");
    line(&sb, "#include \"sel_label.h\"");
    line(&sb, "");
    sb_printf(&sb, "/* the move names' font: Arial Bold Italic at %d texels, each glyph's coverage four bits a texel,\n", FONT_PX);
    line(&sb, "   two to a byte with the left one low, rows of the glyph's width; its top is the line's top */");
    line(&sb, "const SEL_GLYPH sel_font_glyph[SEL_FONT_CHARS] = {");
    ofs = 0;
    for (int i = 0; i < 95; i++) {
        const FontGlyph *fg = &glyphs[i];
        int code = 32 + i;
        char one[2] = {(char)code, 0};
        sb_printf(&sb, "\t{ %d, %d, %lld, %lld },\t/* '%s' */\n", fg->left, fg->width, (long long)fg->advance, (long long)ofs,
                  code == 92 ? "backslash" : code == 42 ? "star" : one);
        ofs += ceil(fg->width * glyph_h / 2.0);
    }
    line(&sb, "} ;");
    line(&sb, "");
    sb_printf(&sb, "const Uint8 sel_font_bits[%lld] = {\n", (long long)ofs);
    all = util_xmalloc((size_t)ofs + 1);
    for (int i = 0; i < 95; i++) {
        int n = glyphs[i].width * glyph_h;
        for (int k = 0; k < n; k += 2) {
            int lo = glyphs[i].bits[k], hi = k + 1 < n ? glyphs[i].bits[k + 1] : 0;
            all[nall++] = (unsigned char)((hi << 4) | lo);
        }
        free(glyphs[i].bits);
    }
    byte_lines(&sb, all, nall, 24);
    free(all);
    line(&sb, "} ;");
    line(&sb, "");
    line(&sb, "/* the assist type symbols, by sel_glow_step_tbl's label: coverage in the high nibble, shade in the low */");
    line(&sb, "const Uint8 sel_icon_bits[SEL_ICON_TYPES][SEL_ICON_SIZE * SEL_ICON_SIZE] = {");
    for (int t = 0; t < NTYPES; t++) {
        sb_printf(&sb, "\t{\t/* %s */\n", TYPES[t]);
        byte_lines(&sb, icons[t], ICON_SIZE * ICON_SIZE, 24);
        line(&sb, "\t},");
    }
    line(&sb, "} ;");
    line(&sb, "");
    line(&sb, "/*==============================================================*/");
    line(&sb, "/*\tEnd of File.\t\t\t\t\t\t\t\t\t\t\t\t*/");
    line(&sb, "/*==============================================================*/");
    line(&sb, "/* \"sel_label_art.c\" End of File\t*/");
    *c_text = sb_take(&sb);

    /* ---- include/sel_label.h (the former script's here-string, with no newline after #endif) ---- */
    sb_printf(&sb,
              "/* The select screen's assist pillar labels: the move each assist type does, by name, with a symbol of its "
              "type. */\n"
              "#ifndef SEL_LABEL_H\n"
              "#define SEL_LABEL_H\n"
              "\n"
              "#define SEL_FONT_FIRST\t32\t\t/* the font's first character */\n"
              "#define SEL_FONT_CHARS\t95\t\t/* and how many */\n"
              "#define SEL_FONT_H\t\t%d\t\t/* each glyph's rows */\n"
              "#define SEL_FONT_ASCENT\t%lld\t\t/* the baseline, from the top */\n"
              "#define SEL_ICON_TYPES\t%d\t\t/* the assist types: sel_glow_step_tbl's labels */\n"
              "#define SEL_ICON_SIZE\t%d\t\t/* each symbol's texels across and down */\n"
              "\n"
              "typedef struct SEL_GLYPH {\n"
              "\tSint8\tleft;\t\t/* its first column, from the pen */\n"
              "\tUint8\twidth;\t\t/* its columns */\n"
              "\tUint8\tadvance;\t/* the pen's move after it, in quarter texels */\n"
              "\tUint32\tofs;\t\t/* where its bits start in sel_font_bits */\n"
              "} SEL_GLYPH;\n"
              "\n"
              "extern const SEL_GLYPH sel_font_glyph[SEL_FONT_CHARS];\n"
              "extern const Uint8 sel_font_bits[];\n"
              "extern const Uint8 sel_icon_bits[SEL_ICON_TYPES][SEL_ICON_SIZE * SEL_ICON_SIZE];\n"
              "\n"
              "#endif",
              glyph_h, (long long)ascent, NTYPES, ICON_SIZE);
    *h_text = sb_take(&sb);
}
