#!/usr/bin/env python3
"""
Pure-stdlib BMP -> PNG sheet & zoomed comparison builder for visual graphics verification.
Reads 24/32-bit BMPs written by main_sdl.c save_bmp() and writes 24-bit RGB PNGs.
"""

import argparse
import os
import struct
import zlib

# 5x7 monochrome font (MSB bit 4 = left column)
FONT_5X7 = {
    ' ': [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00],
    '0': [0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E],
    '1': [0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E],
    '2': [0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F],
    '3': [0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E],
    '4': [0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02],
    '5': [0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E],
    '6': [0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E],
    '7': [0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08],
    '8': [0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E],
    '9': [0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C],
    'A': [0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11],
    'B': [0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E],
    'C': [0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E],
    'D': [0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C],
    'E': [0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F],
    'F': [0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10],
    'G': [0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F],
    'H': [0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11],
    'I': [0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E],
    'J': [0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C],
    'K': [0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11],
    'L': [0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F],
    'M': [0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11],
    'N': [0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11],
    'O': [0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E],
    'P': [0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10],
    'Q': [0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D],
    'R': [0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11],
    'S': [0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E],
    'T': [0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04],
    'U': [0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E],
    'V': [0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04],
    'W': [0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A],
    'X': [0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11],
    'Y': [0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04],
    'Z': [0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F],
    ':': [0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00],
    '-': [0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00],
    '+': [0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00],
    '.': [0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C],
    ',': [0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08],
    '/': [0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00],
    '(': [0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02],
    ')': [0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08],
    '=': [0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00],
    '_': [0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F],
    '%': [0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03],
}


def read_bmp(path: str):
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] != b"BM":
        raise ValueError(f"Not a BMP file: {path}")
    pix_off = struct.unpack_from("<I", data, 10)[0]
    w, h = struct.unpack_from("<ii", data, 18)
    bpp = struct.unpack_from("<H", data, 28)[0]
    top_down = h < 0
    h = abs(h)
    if bpp not in (24, 32):
        raise ValueError(f"Unsupported BMP bpp={bpp}: {path}")
    stride = ((w * bpp + 31) // 32) * 4
    rgb = bytearray(w * h * 3)
    step = bpp // 8
    row_bytes = w * step
    for y in range(h):
        sy = y if top_down else (h - 1 - y)
        row_off = pix_off + sy * stride
        dst_off = y * w * 3
        row_slice = data[row_off : row_off + row_bytes]
        rgb[dst_off : dst_off + w * 3 : 3] = row_slice[2::step]
        rgb[dst_off + 1 : dst_off + w * 3 : 3] = row_slice[1::step]
        rgb[dst_off + 2 : dst_off + w * 3 : 3] = row_slice[0::step]
    return w, h, rgb


def write_png(path: str, w: int, h: int, rgb: bytes):
    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    raw = bytearray()
    row_bytes = w * 3
    for y in range(h):
        raw.append(0)
        raw.extend(rgb[y * row_bytes : (y + 1) * row_bytes])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", ihdr))
        f.write(chunk(b"IDAT", idat))
        f.write(chunk(b"IEND", b""))


def draw_text(buf: bytearray, bw: int, bh: int, x: int, y: int, text: str, color=(255, 232, 96), scale=2):
    r, g, b = color
    for ch in text.upper():
        rows = FONT_5X7.get(ch)
        if rows is not None:
            for ry in range(7):
                bits = rows[ry]
                for rx in range(5):
                    if not (bits & (0x10 >> rx)):
                        continue
                    for sy in range(scale):
                        for sx in range(scale):
                            px = x + rx * scale + sx
                            py = y + ry * scale + sy
                            if 0 <= px < bw and 0 <= py < bh:
                                off = (py * bw + px) * 3
                                buf[off], buf[off + 1], buf[off + 2] = r, g, b
        x += 6 * scale


def resize_nearest(rgb: bytearray, sw: int, sh: int, dw: int, dh: int) -> bytearray:
    out = bytearray(dw * dh * 3)
    for dy in range(dh):
        sy = min(int(dy * sh / dh), sh - 1)
        srow = sy * sw * 3
        drow = dy * dw * 3
        for dx in range(dw):
            sx = min(int(dx * sw / dw), sw - 1)
            out[drow + dx * 3 : drow + dx * 3 + 3] = rgb[srow + sx * 3 : srow + sx * 3 + 3]
    return out


def crop_fractional(rgb: bytearray, sw: int, sh: int, box, out_w: int, out_h: int) -> bytearray:
    fx0, fy0, fx1, fy1 = box
    cx0 = max(0, min(sw - 1, int(round(fx0 * sw))))
    cy0 = max(0, min(sh - 1, int(round(fy0 * sh))))
    cx1 = max(cx0 + 1, min(sw, int(round(fx1 * sw))))
    cy1 = max(cy0 + 1, min(sh, int(round(fy1 * sh))))
    cw, ch = cx1 - cx0, cy1 - cy0
    sub = bytearray(cw * ch * 3)
    for y in range(ch):
        s_off = ((cy0 + y) * sw + cx0) * 3
        sub[y * cw * 3 : (y + 1) * cw * 3] = rgb[s_off : s_off + cw * 3]
    return resize_nearest(sub, cw, ch, out_w, out_h)


def blit(dst: bytearray, dw: int, dh: int, src: bytearray, sw: int, sh: int, ox: int, oy: int):
    for y in range(sh):
        if not (0 <= oy + y < dh):
            continue
        d_off = ((oy + y) * dw + ox) * 3
        s_off = y * sw * 3
        dst[d_off : d_off + sw * 3] = src[s_off : s_off + sw * 3]


def build_sheet(items, cols: int, tile_w: int, tile_h: int, box, out_path: str):
    n = len(items)
    rows = (n + cols - 1) // cols
    pad = 8
    hdr = 26
    sheet_w = cols * tile_w + (cols + 1) * pad
    sheet_h = rows * (tile_h + hdr) + (rows + 1) * pad
    canvas = bytearray([20] * (sheet_w * sheet_h * 3))

    for idx, (label, path) in enumerate(items):
        w, h, rgb = read_bmp(path)
        if box is not None:
            panel = crop_fractional(rgb, w, h, box, tile_w, tile_h)
        else:
            # Keep tile's aspect cleanly inside (tile_w, tile_h) letterboxed
            scale = min(tile_w / w, tile_h / h)
            rw = max(1, int(round(w * scale)))
            rh = max(1, int(round(h * scale)))
            resized = resize_nearest(rgb, w, h, rw, rh)
            panel = bytearray([10] * (tile_w * tile_h * 3))
            blit(panel, tile_w, tile_h, resized, rw, rh, (tile_w - rw) // 2, (tile_h - rh) // 2)

        r = idx // cols
        c = idx % cols
        ox = pad + c * (tile_w + pad)
        oy = pad + r * (tile_h + hdr + pad)
        draw_text(canvas, sheet_w, sheet_h, ox + 4, oy + 6, f"{label} ({w}x{h})")
        blit(canvas, sheet_w, sheet_h, panel, tile_w, tile_h, ox, oy + hdr)

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    write_png(out_path, sheet_w, sheet_h, canvas)
    print(f"[sheet] Wrote {out_path} ({sheet_w}x{sheet_h}, {n} panels)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, help="Output PNG path")
    ap.add_argument("--cols", type=int, default=2, help="Grid columns")
    ap.add_argument("--tile-w", type=int, default=640, help="Panel width")
    ap.add_argument("--tile-h", type=int, default=360, help="Panel height")
    ap.add_argument("--box", default=None, help="Optional normalized crop fx0,fy0,fx1,fy1")
    ap.add_argument("items", nargs="+", help="LABEL=PATH pairs")
    args = ap.parse_args()

    box = tuple(float(v) for v in args.box.split(",")) if args.box else None
    pairs = [item.split("=", 1) for item in args.items]
    build_sheet(pairs, args.cols, args.tile_w, args.tile_h, box, args.out)


if __name__ == "__main__":
    main()
