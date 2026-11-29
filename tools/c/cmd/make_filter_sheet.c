/* Build RGB PNG comparison sheets from 24/32-bit BMP captures. */
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <shlobj.h>
#include <unicase.h>
#include <unistr.h>
#include <zlib.h>

#include "util.h"

enum { PAD = 8, HEADER = 26, RGB = 3 };

typedef struct { int w, h; uint8_t *pixels; } Image;
typedef struct { const char *out; int cols, tile_w, tile_h; bool crop, help; double box[4]; StrList items; } Options;

static const uint8_t font[][7] = {
    [' '] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    ['0'] = {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E},
    ['1'] = {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E},
    ['2'] = {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},
    ['3'] = {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E},
    ['4'] = {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02},
    ['5'] = {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    ['6'] = {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E},
    ['7'] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    ['8'] = {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},
    ['9'] = {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
    ['A'] = {0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11},
    ['B'] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E},
    ['C'] = {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},
    ['D'] = {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C},
    ['E'] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F},
    ['F'] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
    ['G'] = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F},
    ['H'] = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11},
    ['I'] = {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},
    ['J'] = {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C},
    ['K'] = {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},
    ['L'] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
    ['M'] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11},
    ['N'] = {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11},
    ['O'] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    ['P'] = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10},
    ['Q'] = {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D},
    ['R'] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
    ['S'] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E},
    ['T'] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
    ['U'] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    ['V'] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04},
    ['W'] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A},
    ['X'] = {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
    ['Y'] = {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04},
    ['Z'] = {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},
    [':'] = {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00},
    ['-'] = {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00},
    ['+'] = {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00},
    ['.'] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C},
    [','] = {0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08},
    ['/'] = {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00},
    ['('] = {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02},
    [')'] = {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08},
    ['='] = {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00},
    ['_'] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F},
    ['%'] = {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03},
};

static const char usage[] =
    "usage: make_filter_sheet --out PATH [--cols N] [--tile-w N] [--tile-h N]\n"
    "                         [--box X0,Y0,X1,Y1] LABEL=PATH [LABEL=PATH ...]\n";

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)((unsigned)p[0] | (unsigned)p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)le16(p) | (uint32_t)le16(p + 2) << 16;
}

static size_t rgb_size(uint64_t w, uint64_t h)
{
    if (!w || !h || w > INT_MAX || h > INT_MAX || w * h > SIZE_MAX / RGB)
        util_die("make_filter_sheet: image dimensions are too large");
    return (size_t)(w * h) * RGB;
}

static wchar_t *wide_path(const char *path)
{
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (!count) util_die("make_filter_sheet: invalid path %s", path);
    wchar_t *wide = util_xcalloc((size_t)count, sizeof *wide);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, count);
    return wide;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    wchar_t *wide = wide_path(path);
    FILE *file = _wfopen(wide, L"rb");
    free(wide);
    if (!file || _fseeki64(file, 0, SEEK_END)) util_die("make_filter_sheet: cannot read %s", path);
    int64_t size = _ftelli64(file);
    if (size < 0 || (uint64_t)size > SIZE_MAX || _fseeki64(file, 0, SEEK_SET))
        util_die("make_filter_sheet: cannot size %s", path);
    *len = (size_t)size;
    uint8_t *data = util_xmalloc(*len);
    bool ok = fread(data, 1, *len, file) == *len;
    if (fclose(file) || !ok) util_die("make_filter_sheet: cannot read %s", path);
    return data;
}

static Image read_bmp(const char *path)
{
    size_t len = 0;
    uint8_t *data = read_file(path, &len);
    if (len < 54 || memcmp(data, "BM", 2) || le32(data + 14) < 40)
        util_die("make_filter_sheet: invalid BMP %s", path);
    uint32_t offset = le32(data + 10);
    int32_t w = (int32_t)le32(data + 18), signed_h = (int32_t)le32(data + 22);
    uint16_t bpp = le16(data + 28);
    if (w <= 0 || signed_h == 0 || signed_h == INT32_MIN || (bpp != 24 && bpp != 32) || le16(data + 26) != 1)
        util_die("make_filter_sheet: expected a 24-bit or 32-bit BMP %s", path);
    int h = signed_h > 0 ? signed_h : -signed_h;
    size_t step = bpp / 8u;
    uint64_t stride = ((uint64_t)w * step + 3) & ~UINT64_C(3);
    if (offset < 54 || offset > len || stride > (len - offset) / (uint64_t)h)
        util_die("make_filter_sheet: truncated BMP %s", path);
    Image image = {w, h, util_xmalloc(rgb_size((uint64_t)w, (uint64_t)h))};
    for (int y = 0; y < h; y++) {
        int source_y = signed_h < 0 ? y : h - y - 1;
        const uint8_t *src = data + offset + (size_t)source_y * (size_t)stride;
        uint8_t *dst = image.pixels + (size_t)y * (size_t)w * RGB;
        for (int x = 0; x < w; x++, src += step, dst += RGB) {
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
        }
    }
    free(data);
    return image;
}

static void be32(StrBuf *buf, uint32_t value)
{
    const uint8_t bytes[] = {(uint8_t)(value >> 24), (uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value};
    sb_putn(buf, (const char *)bytes, sizeof bytes);
}

static void png_chunk(StrBuf *png, const char *tag, const void *data, uint32_t len)
{
    uLong crc = crc32(0, (const Bytef *)tag, 4);
    be32(png, len);
    sb_putn(png, tag, 4);
    if (len) {
        crc = crc32(crc, data, len);
        sb_putn(png, data, len);
    }
    be32(png, (uint32_t)crc);
}

static void write_png(const char *path, const Image *image)
{
    size_t row = (size_t)image->w * RGB;
    if (row + 1 > UINT_MAX / (unsigned)image->h)
        util_die("make_filter_sheet: PNG data is too large");
    uLong raw_size = (uLong)((row + 1) * (size_t)image->h);
    uint8_t *raw = util_xmalloc(raw_size);
    for (int y = 0; y < image->h; y++) {
        size_t offset = (size_t)y * (row + 1);
        raw[offset] = 0;
        memcpy(raw + offset + 1, image->pixels + (size_t)y * row, row);
    }
    uLongf compressed_size = compressBound(raw_size);
    if (compressed_size < raw_size) util_die("make_filter_sheet: compressed PNG is too large");
    uint8_t *compressed = util_xmalloc(compressed_size);
    if (compress2(compressed, &compressed_size, raw, raw_size, 6) != Z_OK)
        util_die("make_filter_sheet: PNG compression failed");
    free(raw);

    StrBuf header, png;
    sb_init(&header);
    sb_init(&png);
    be32(&header, (uint32_t)image->w);
    be32(&header, (uint32_t)image->h);
    sb_putn(&header, "\x08\x02\0\0\0", 5);
    sb_putn(&png, "\x89PNG\r\n\x1a\n", 8);
    png_chunk(&png, "IHDR", header.s, (uint32_t)header.len);
    png_chunk(&png, "IDAT", compressed, (uint32_t)compressed_size);
    png_chunk(&png, "IEND", NULL, 0);
    free(compressed);
    sb_free(&header);

    wchar_t *wide = wide_path(path);
    DWORD size = GetFullPathNameW(wide, 0, NULL, NULL);
    if (!size) util_die("make_filter_sheet: invalid output path %s", path);
    wchar_t *full = util_xcalloc(size, sizeof *full), *name = NULL;
    DWORD length = GetFullPathNameW(wide, size, full, &name);
    if (!length || length >= size || !name) util_die("make_filter_sheet: invalid output path %s", path);
    wchar_t first = *name;
    *name = L'\0';
    int status = SHCreateDirectoryExW(NULL, full, NULL);
    if (status != ERROR_SUCCESS && status != ERROR_ALREADY_EXISTS && status != ERROR_FILE_EXISTS)
        util_die("make_filter_sheet: cannot create the directory for %s (error %d)", path, status);
    *name = first;
    FILE *file = _wfopen(full, L"wb");
    if (!file) util_die("make_filter_sheet: cannot write %s", path);
    bool ok = fwrite(png.s, 1, png.len, file) == png.len;
    if (fclose(file) || !ok) util_die("make_filter_sheet: cannot write %s", path);
    free(full);
    free(wide);
    sb_free(&png);
}

static uint8_t *pixel_at(const Image *image, int x, int y)
{
    return image->pixels + ((size_t)y * (size_t)image->w + (size_t)x) * RGB;
}

static void draw_label(Image *image, int x, int y, const char *text)
{
    size_t upper_len = 0;
    uint8_t *upper = u8_toupper((const uint8_t *)text, strlen(text), NULL, NULL, NULL, &upper_len);
    if (!upper) util_die("make_filter_sheet: could not uppercase a label");
    const uint8_t *end = upper + upper_len;
    for (const uint8_t *p = upper; p < end && x < image->w; x += 12) {
        ucs4_t cp;
        p += u8_mbtouc(&cp, p, (size_t)(end - p));
        if (cp >= sizeof font / sizeof *font) continue;
        for (int dy = 0; dy < 14 && y + dy < image->h; dy++) {
            for (int dx = 0; dx < 10 && x + dx < image->w; dx++) {
                if (!(font[cp][dy / 2] & (0x10 >> (dx / 2)))) continue;
                uint8_t *pixel = pixel_at(image, x + dx, y + dy);
                pixel[0] = 255;
                pixel[1] = 232;
                pixel[2] = 96;
            }
        }
    }
    free(upper);
}

static int crop_edge(double fraction, int size, int low, int high)
{
    double edge = nearbyint(fraction * size); /* Python's ties-to-even rounding */
    if (edge <= low) return low;
    if (edge >= high) return high;
    return (int)edge;
}

static void draw_panel(Image *sheet, const Image *src, int ox, int oy, const Options *opts)
{
    int left = 0, top = 0, width = src->w, height = src->h;
    int w = opts->tile_w, h = opts->tile_h;
    if (opts->crop) {
        left = crop_edge(opts->box[0], width, 0, width - 1);
        top = crop_edge(opts->box[1], height, 0, height - 1);
        width = crop_edge(opts->box[2], width, left + 1, width) - left;
        height = crop_edge(opts->box[3], height, top + 1, height) - top;
    } else {
        double scale = fmin((double)w / width, (double)h / height);
        for (int y = 0; y < h; y++) memset(pixel_at(sheet, ox, oy + y), 10, (size_t)w * RGB);
        w = (int)fmax(1, nearbyint(width * scale));
        h = (int)fmax(1, nearbyint(height * scale));
        ox += (opts->tile_w - w) / 2;
        oy += (opts->tile_h - h) / 2;
    }
    for (int y = 0; y < h; y++) {
        int sy = top + (int)((int64_t)y * height / h);
        uint8_t *dst = pixel_at(sheet, ox, oy + y);
        for (int x = 0; x < w; x++, dst += RGB) {
            int sx = left + (int)((int64_t)x * width / w);
            memcpy(dst, pixel_at(src, sx, sy), RGB);
        }
    }
}

static int positive_int(const char *s)
{
    int64_t n;
    if (!util_py_int(s, 10, &n) || n < 1 || n > INT_MAX)
        util_die("make_filter_sheet: expected a positive integer, got %s", s);
    return (int)n;
}

static void read_box(const char *value, double box[4])
{
    const char *part = value;
    for (size_t i = 0; i < 4; i++) {
        char *end;
        box[i] = strtod(part, &end);
        if (end == part || !isfinite(box[i])) util_die("make_filter_sheet: invalid crop %s", value);
        while (util_py_isspace((unsigned char)*end)) end++;
        if (*end != (i < 3 ? ',' : '\0')) util_die("make_filter_sheet: expected four crop coordinates");
        if (i < 3) part = end + 1;
    }
}

static Options parse_options(int argc, char **argv)
{
    enum { OPT_OUT, OPT_COLS, OPT_TILE_W, OPT_TILE_H, OPT_BOX, OPT_HELP };
    static const char *const names[] = {"--out", "--cols", "--tile-w", "--tile-h", "--box", "--help"};
    Options opts = {.cols = 2, .tile_w = 640, .tile_h = 360};
    bool flags = true;
    const char *box = NULL;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (flags && !strcmp(arg, "--")) {
            flags = false;
            continue;
        }
        if (!flags || arg[0] != '-') {
            strlist_push(&opts.items, arg);
            continue;
        }
        const char *equals = strchr(arg, '=');
        size_t n = equals ? (size_t)(equals - arg) : strlen(arg);
        int option = -1;
        if (n == 2 && !strncmp(arg, "-h", n)) option = OPT_HELP;
        else if (n > 2 && !strncmp(arg, "--", 2)) {
            for (size_t j = 0; j < sizeof names / sizeof *names; j++) {
                if (strncmp(arg, names[j], n)) continue;
                if (option != -1) util_die("make_filter_sheet: ambiguous option %.*s", (int)n, arg);
                option = (int)j;
            }
        }
        if (option == -1) util_die("make_filter_sheet: unknown option %.*s", (int)n, arg);
        if (option == OPT_HELP) {
            if (equals) util_die("make_filter_sheet: help takes no value");
            opts.help = true;
            return opts;
        }
        if (!equals && (i + 1 == argc || !strncmp(argv[i + 1], "--", 2) || !strcmp(argv[i + 1], "-h")))
            util_die("make_filter_sheet: missing value for %s", arg);
        const char *value = equals ? equals + 1 : argv[++i];
        if (option == OPT_OUT) opts.out = value;
        else if (option == OPT_COLS) opts.cols = positive_int(value);
        else if (option == OPT_TILE_W) opts.tile_w = positive_int(value);
        else if (option == OPT_TILE_H) opts.tile_h = positive_int(value);
        else if (option == OPT_BOX) box = value;
    }
    if (!opts.out || !*opts.out || !opts.items.n) util_die("%s", usage);
    if (box && *box) {
        read_box(box, opts.box);
        opts.crop = true;
    }
    for (size_t i = 0; i < opts.items.n; i++) {
        if (!strchr(opts.items.v[i], '=')) util_die("make_filter_sheet: expected LABEL=PATH, got %s", opts.items.v[i]);
    }
    return opts;
}

static void build_sheet(const Options *opts)
{
    size_t n = opts->items.n;
    uint64_t cols = (uint64_t)opts->cols, rows = (n + cols - 1) / cols;
    uint64_t tile_pitch = (uint64_t)opts->tile_w + PAD, row_pitch = (uint64_t)opts->tile_h + HEADER + PAD;
    uint64_t w = cols * tile_pitch + PAD, h = rows * row_pitch + PAD;
    size_t bytes = rgb_size(w, h);
    Image sheet = {(int)w, (int)h, util_xmalloc(bytes)};
    memset(sheet.pixels, 20, bytes);

    for (size_t i = 0; i < n; i++) {
        char *item = opts->items.v[i], *separator = strchr(item, '=');
        *separator = '\0';
        Image src = read_bmp(separator + 1);
        int x = (int)(PAD + (i % cols) * tile_pitch);
        int y = (int)(PAD + (i / cols) * row_pitch);
        StrBuf label;
        sb_init(&label);
        sb_printf(&label, "%s (%dx%d)", item, src.w, src.h);
        draw_label(&sheet, x + 4, y + 6, label.s);
        sb_free(&label);
        draw_panel(&sheet, &src, x, y + HEADER, opts);
        free(src.pixels);
    }
    write_png(opts->out, &sheet);
    printf("[sheet] Wrote %s (%dx%d, %zu panels)\n", opts->out, sheet.w, sheet.h, n);
    free(sheet.pixels);
}

int wmain(int argc, wchar_t **wide_argv);

int wmain(int argc, wchar_t **wide_argv)
{
    char **argv = util_xcalloc((size_t)argc, sizeof *argv);
    for (int i = 0; i < argc; i++) {
        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[i], -1, NULL, 0, NULL, NULL);
        if (!size) util_die("make_filter_sheet: cannot read argument %d", i);
        argv[i] = util_xmalloc((size_t)size);
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_argv[i], -1, argv[i], size, NULL, NULL);
    }
    Options opts = parse_options(argc, argv);
    if (opts.help) fputs(usage, stdout);
    else build_sheet(&opts);
    strlist_free(&opts.items);
    for (int i = 0; i < argc; i++) free(argv[i]);
    free(argv);
    return 0;
}

