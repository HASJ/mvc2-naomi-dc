#!/usr/bin/env python3
"""
Generate C weight lookup arrays (rd_gpu_weights.h) for ArtCNN C4F16 and
NNEDI3 (nns32, win8x4) from cached upstream shaders, and optionally verify
packed weight tables against direct upstream shader evaluation.

Usage:
  python ports/port/tools/gen_filter_weights.py --verify
"""

import argparse
import math
import os
import re
import struct

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
ARTCNN_PATH = os.path.join(ROOT, "ports", "build-deps", "filter_sources", "ArtCNN_C4F16.glsl")
NNEDI3_PATH = os.path.join(ROOT, "ports", "build-deps", "filter_sources", "nnedi3-nns32-win8x4.hook")
OUT_PATH = os.path.join(ROOT, "ports", "port", "render", "rd_gpu_weights.h")

NUM_RE = r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?"


def int_bits_to_float(i: int) -> float:
    return struct.unpack("<f", struct.pack("<i", i))[0]


def parse_artcnn(path: str):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()

    blocks = re.split(r"(?=^//!DESC )", text, flags=re.MULTILINE)
    conv_blocks = [b for b in blocks if b.startswith("//!DESC ArtCNN C4F16 (Conv2D")]
    if len(conv_blocks) != 7:
        raise ValueError(f"Expected 7 Conv2D blocks in {path}, found {len(conv_blocks)}")

    # Packed array: [25][145][4]
    # Layer 0..5 -> 4 og rows each (rows 0..23)
    # Layer 6    -> 1 og row (row 24)
    # Column 0 = bias float4; Layer 0 puts k=0..8 at x=1..9.
    # Layers 1..6 put M4 column c (0..3) of input group ig (0..3), kernel k (0..8 = ky*3+kx)
    # at x = 1 + (ig*9 + k)*4 + c.
    tex = [[[0.0, 0.0, 0.0, 0.0] for _ in range(145)] for _ in range(25)]
    parsed_layers = []

    bias_re = re.compile(
        r"V4\s+result([0-3])\s*=\s*V4\(\s*("
        + NUM_RE + r")\s*,\s*(" + NUM_RE + r")\s*,\s*("
        + NUM_RE + r")\s*,\s*(" + NUM_RE + r")\s*\);"
    )
    l0_re = re.compile(
        r"result([0-3])\s*\+=\s*V4\(\s*("
        + NUM_RE + r")\s*,\s*(" + NUM_RE + r")\s*,\s*("
        + NUM_RE + r")\s*,\s*(" + NUM_RE + r")\s*\)\s*\*\s*inp_0_([0-2])_([0-2]);"
    )
    m4_re = re.compile(
        r"result([0-3])\s*\+=\s*M4\(\s*([^)]+)\)\s*\*\s*inp_([0-3])_([0-2])_([0-2]);"
    )

    for layer_idx, blk in enumerate(conv_blocks):
        biases = {}
        for m in bias_re.finditer(blk):
            og = int(m.group(1))
            b = [float(m.group(i)) for i in range(2, 6)]
            biases[og] = b
            tex[layer_idx * 4 + og][0] = b

        expected_ogs = 1 if layer_idx == 6 else 4
        if len(biases) != expected_ogs:
            raise ValueError(f"Layer {layer_idx}: expected {expected_ogs} biases, got {len(biases)}")

        relu = "max(result0, V4(0.0))" in blk

        if layer_idx == 0:
            weights = {}
            for m in l0_re.finditer(blk):
                og = int(m.group(1))
                w = [float(m.group(i)) for i in range(2, 6)]
                kx = int(m.group(6))
                ky = int(m.group(7))
                k = ky * 3 + kx
                weights[(og, 0, kx, ky)] = w
                tex[og][1 + k] = w
            if len(weights) != 4 * 9:
                raise ValueError(f"Layer 0: expected 36 terms, got {len(weights)}")
            parsed_layers.append({"biases": biases, "weights": weights, "relu": relu})
        else:
            weights = {}
            for m in m4_re.finditer(blk):
                og = int(m.group(1))
                vals = [float(x.strip()) for x in m.group(2).split(",")]
                if len(vals) != 16:
                    raise ValueError(f"Layer {layer_idx}: M4 needs 16 floats, got {len(vals)}")
                ig = int(m.group(3))
                kx = int(m.group(4))
                ky = int(m.group(5))
                k = ky * 3 + kx
                weights[(og, ig, kx, ky)] = vals
                row = layer_idx * 4 + og
                # GLSL mat4 is column-major: vals[0..3]=col0, vals[4..7]=col1, ...
                for c in range(4):
                    col_x = 1 + ((ig * 9 + k) * 4) + c
                    tex[row][col_x] = vals[c * 4 : c * 4 + 4]
            expected_terms = expected_ogs * 4 * 9
            if len(weights) != expected_terms:
                raise ValueError(f"Layer {layer_idx}: expected {expected_terms} M4 terms, got {len(weights)}")
            parsed_layers.append({"biases": biases, "weights": weights, "relu": relu})

    return tex, parsed_layers


def parse_nnedi3(path: str):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()

    blocks = re.split(r"(?=^//!DESC )", text, flags=re.MULTILINE)
    y_blk = [b for b in blocks if b.startswith("//!DESC NNEDI3 (double_y")]
    x_blk = [b for b in blocks if b.startswith("//!DESC NNEDI3 (double_x")]
    if len(y_blk) != 1 or len(x_blk) != 1:
        raise ValueError(f"Expected 1 double_y and 1 double_x block, got {len(y_blk)}, {len(x_blk)}")
    y_blk = y_blk[0]
    x_blk = x_blk[0]

    w_re = re.compile(r"W\(\s*([0-7])\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*,\s*(-?\d+)\s*\)")
    ws_re = re.compile(r"WS\(\s*(-?\d+)\s*,\s*(-?\d+)\s*\)")
    line_re = re.compile(r"^sum1=.*?;sum2=.*?;WS\([^\)]+\);", re.MULTILINE)
    off_re = re.compile(r"samples\[([0-7])\]\[([0-3])\]\s*=\s*HOOKED_texOff\(vec2\(\s*(" + NUM_RE + r")\s*,\s*(" + NUM_RE + r")\s*\)\)")

    def parse_pass(blk: str):
        lines = line_re.findall(blk)
        if len(lines) != 32:
            raise ValueError(f"Expected 32 neuron lines, got {len(lines)}")
        neurons = []
        for ln in lines:
            s1_part, s2_part = ln.split(";sum2=", 1)
            w1 = {}
            for m in w_re.finditer(s1_part):
                w1[int(m.group(1))] = [int_bits_to_float(int(m.group(k))) for k in range(2, 6)]
            w2 = {}
            for m in w_re.finditer(s2_part):
                w2[int(m.group(1))] = [int_bits_to_float(int(m.group(k))) for k in range(2, 6)]
            if set(w1.keys()) != set(range(8)) or set(w2.keys()) != set(range(8)):
                raise ValueError("Missing W(0..7) terms in nnedi3 neuron line")
            m_ws = ws_re.search(s2_part)
            if not m_ws:
                raise ValueError("Missing WS(b1, b2) in nnedi3 neuron line")
            b1 = int_bits_to_float(int(m_ws.group(1)))
            b2 = int_bits_to_float(int(m_ws.group(2)))
            neurons.append({
                "w1": [w1[i] for i in range(8)],
                "w2": [w2[i] for i in range(8)],
                "b": [b1, b2, 0.0, 0.0],
            })

        offsets = [[None for _ in range(4)] for _ in range(8)]
        for m in off_re.finditer(blk):
            i = int(m.group(1))
            j = int(m.group(2))
            dx = int(round(float(m.group(3))))
            dy = int(round(float(m.group(4))))
            offsets[i][j] = (dx, dy)
        if any(offsets[i][j] is None for i in range(8) for j in range(4)):
            raise ValueError("Incomplete sample offsets in nnedi3 block")
        return neurons, offsets

    neurons_y, off_y = parse_pass(y_blk)
    neurons_x, off_x = parse_pass(x_blk)

    # Verify off_y matches expected dx=-3..4, dy=-1..2 grid
    for i in range(8):
        for j in range(4):
            if off_y[i][j] != (i - 3, j - 1):
                raise ValueError(f"Unexpected double_y offset at ({i},{j}): {off_y[i][j]}")

    # Packed array: [32][17][4] (x=0..7 sum1, x=8..15 sum2, x=16 bias)
    tex = [n["w1"] + n["w2"] + [n["b"]] for n in neurons_y]
    return tex, neurons_y, off_y, neurons_x, off_x


def verify_artcnn(tex, parsed_layers):
    H, W = 12, 12
    luma = [[min(max(0.1 + 0.04 * x + 0.03 * y + (0.35 if x >= y else 0.0), 0.0), 1.0)
             for x in range(W)] for y in range(H)]

    def clamp_sample(grid, x, y):
        return grid[min(max(y, 0), len(grid) - 1)][min(max(x, 0), len(grid[0]) - 1)]

    # Direct upstream evaluation
    ref_conv2d = None
    ref_prev = None
    for li, layer in enumerate(parsed_layers):
        nog = 1 if li == 6 else 4
        groups = [[[[0.0, 0.0, 0.0, 0.0] for _ in range(W)] for _ in range(H)] for _ in range(nog)]
        for y in range(H):
            for x in range(W):
                for og in range(nog):
                    res = list(layer["biases"][og])
                    if li == 0:
                        for ky in range(3):
                            for kx in range(3):
                                v = clamp_sample(luma, x + kx - 1, y + ky - 1)
                                w = layer["weights"][(og, 0, kx, ky)]
                                for c in range(4):
                                    res[c] += w[c] * v
                    else:
                        for ig in range(4):
                            for ky in range(3):
                                for kx in range(3):
                                    if li == 6:
                                        a = clamp_sample(ref_prev[ig], x + kx - 1, y + ky - 1)
                                        b = clamp_sample(ref_conv2d[ig], x + kx - 1, y + ky - 1)
                                        vec = [a[c] + b[c] for c in range(4)]
                                    else:
                                        vec = clamp_sample(ref_prev[ig], x + kx - 1, y + ky - 1)
                                    m = layer["weights"][(og, ig, kx, ky)]
                                    for r in range(4):
                                        res[r] += (
                                            m[0 * 4 + r] * vec[0]
                                            + m[1 * 4 + r] * vec[1]
                                            + m[2 * 4 + r] * vec[2]
                                            + m[3 * 4 + r] * vec[3]
                                        )
                    if layer["relu"]:
                        res = [max(v, 0.0) for v in res]
                    groups[og][y][x] = res
        if li == 0:
            ref_conv2d = groups
        ref_prev = groups

    # Packed-texture evaluation (matches HLSL)
    pak_conv2d = None
    pak_prev = None
    for li in range(7):
        nog = 1 if li == 6 else 4
        groups = [[[[0.0, 0.0, 0.0, 0.0] for _ in range(W)] for _ in range(H)] for _ in range(nog)]
        for y in range(H):
            for x in range(W):
                for og in range(nog):
                    row = li * 4 + og
                    res = list(tex[row][0])
                    if li == 0:
                        for ky in range(3):
                            for kx in range(3):
                                k = ky * 3 + kx
                                v = clamp_sample(luma, x + kx - 1, y + ky - 1)
                                w = tex[row][1 + k]
                                for c in range(4):
                                    res[c] += w[c] * v
                    else:
                        for ig in range(4):
                            for ky in range(3):
                                for kx in range(3):
                                    k = ky * 3 + kx
                                    if li == 6:
                                        a = clamp_sample(pak_prev[ig], x + kx - 1, y + ky - 1)
                                        b = clamp_sample(pak_conv2d[ig], x + kx - 1, y + ky - 1)
                                        vec = [a[c] + b[c] for c in range(4)]
                                    else:
                                        vec = clamp_sample(pak_prev[ig], x + kx - 1, y + ky - 1)
                                    base_col = 1 + (ig * 9 + k) * 4
                                    c0 = tex[row][base_col + 0]
                                    c1 = tex[row][base_col + 1]
                                    c2 = tex[row][base_col + 2]
                                    c3 = tex[row][base_col + 3]
                                    for r in range(4):
                                        res[r] += c0[r] * vec[0] + c1[r] * vec[1] + c2[r] * vec[2] + c3[r] * vec[3]
                    if 1 <= li <= 4:
                        res = [max(v, 0.0) for v in res]
                    groups[og][y][x] = res
        if li == 0:
            pak_conv2d = groups
        pak_prev = groups

    max_err = 0.0
    for y in range(H):
        for x in range(W):
            for c in range(4):
                max_err = max(max_err, abs(ref_prev[0][y][x][c] - pak_prev[0][y][x][c]))
    print(f"[verify] ArtCNN_C4F16 max_err = {max_err:.3e}")
    if max_err >= 1e-5:
        raise AssertionError(f"ArtCNN verification failed: max_err={max_err}")


def eval_nnedi3(samples, neurons):
    s_sum = sum(v for col in samples for v in col)
    s_sumsq = sum(v * v for col in samples for v in col)
    mstd0 = s_sum / 32.0
    mstd1 = s_sumsq / 32.0 - mstd0 * mstd0
    mstd2 = (1.0 / math.sqrt(mstd1)) if mstd1 >= 1.192092896e-7 else 0.0
    mstd1 *= mstd2

    wsum = 0.0
    vsum = 0.0
    for n in neurons:
        w1 = n["w1"]
        w2 = n["w2"]
        b = n["b"]
        sum1 = 0.0
        sum2 = 0.0
        for i in range(8):
            s = samples[i]
            sum1 += w1[i][0] * s[0] + w1[i][1] * s[1] + w1[i][2] * s[2] + w1[i][3] * s[3]
            sum2 += w2[i][0] * s[0] + w2[i][1] * s[1] + w2[i][2] * s[2] + w2[i][3] * s[3]
        sum1 = math.exp(sum1 * mstd2 + b[0])
        sum2 = sum2 * mstd2 + b[1]
        wsum += sum1
        vsum += sum1 * (sum2 / (1.0 + abs(sum2)))

    out = mstd0 + 5.0 * vsum / wsum * mstd1
    return min(max(out, 0.0), 1.0)


def verify_nnedi3(tex, neurons_y, off_y, neurons_x, off_x):
    H, W = 12, 12
    img = [[min(max(0.15 + 0.05 * x + 0.02 * y + (0.3 if x + y > 10 else 0.0), 0.0), 1.0)
            for x in range(W)] for y in range(H)]

    def at(x, y):
        return img[min(max(y, 0), H - 1)][min(max(x, 0), W - 1)]

    pak_neurons = [{"w1": tex[n][0:8], "w2": tex[n][8:16], "b": tex[n][16]} for n in range(32)]

    max_err_y = 0.0
    for y in range(2, H - 2):
        for x in range(4, W - 4):
            s_ref = [[at(x + off_y[i][j][0], y + off_y[i][j][1]) for j in range(4)] for i in range(8)]
            s_pak = [[at(x + i - 3, y + j - 1) for j in range(4)] for i in range(8)]
            max_err_y = max(max_err_y, abs(eval_nnedi3(s_ref, neurons_y) - eval_nnedi3(s_pak, pak_neurons)))

    # Verify double_x weight transpose equivalence:
    # Swapping (dx, dy) -> (dy, dx) in double_y's sampling window and evaluating tex yields the
    # exact same output as upstream double_x!
    max_err_x = 0.0
    for y in range(4, H - 4):
        for x in range(2, W - 2):
            s_ref_x = [[at(x + off_x[i][j][0], y + off_x[i][j][1]) for j in range(4)] for i in range(8)]
            s_pak_x = [[at(x + j - 1, y + i - 3) for j in range(4)] for i in range(8)]
            max_err_x = max(max_err_x, abs(eval_nnedi3(s_ref_x, neurons_x) - eval_nnedi3(s_pak_x, pak_neurons)))

    print(f"[verify] NNEDI3_nns32 max_err_y = {max_err_y:.3e}, max_err_x = {max_err_x:.3e}")
    if max_err_y >= 1e-5 or max_err_x >= 1e-5:
        raise AssertionError(f"NNEDI3 verification failed: max_err_y={max_err_y}, max_err_x={max_err_x}")


def fmt_f(x: float) -> str:
    s = f"{x:.9g}"
    if "." not in s and "e" not in s and "E" not in s:
        s += ".0"
    return s + "f"


def write_header(artcnn_tex, nnedi3_tex, out_path):
    lines = [
        "/* Auto-generated by ports/port/tools/gen_filter_weights.py -- DO NOT EDIT */",
        "/*",
        " * ArtCNN C4F16 weights from Artoriuz/ArtCNN (MIT License).",
        " * NNEDI3 nns32 win8x4 weights from mpv-prescalers / nnedi3 (LGPLv3).",
        " */",
        "#ifndef RD_GPU_WEIGHTS_H",
        "#define RD_GPU_WEIGHTS_H",
        "",
        "/* [25][145][4]: layers 0..5 x 4 output groups + layer 6 x 1 output group;",
        " * x=0: bias4; layer 0 puts k=0..8 at x=1..9; layers 1..6 put M4 cols 0..3",
        " * for input group ig (0..3), kernel k (0..8) at x = 1 + (ig*9 + k)*4 + col. */",
        "static const float artcnn_c4f16_tex[25][145][4] = {",
    ]
    for r in range(25):
        row_elems = [f"{{{fmt_f(v[0])},{fmt_f(v[1])},{fmt_f(v[2])},{fmt_f(v[3])}}}" for v in artcnn_tex[r]]
        lines.append("    {")
        for i in range(0, len(row_elems), 4):
            comma = "," if i + 4 < len(row_elems) else ""
            lines.append("        " + ", ".join(row_elems[i : i + 4]) + comma)
        lines.append("    }" + ("," if r < 24 else ""))
    lines.append("};")
    lines.append("")
    lines.append("/* [32][17][4]: 32 neurons; x=0..7 sum1 weights, x=8..15 sum2 weights, x=16 (b1, b2, 0, 0). */")
    lines.append("static const float nnedi3_nns32_tex[32][17][4] = {")
    for r in range(32):
        row_elems = [f"{{{fmt_f(v[0])},{fmt_f(v[1])},{fmt_f(v[2])},{fmt_f(v[3])}}}" for v in nnedi3_tex[r]]
        lines.append("    {")
        for i in range(0, len(row_elems), 4):
            comma = "," if i + 4 < len(row_elems) else ""
            lines.append("        " + ", ".join(row_elems[i : i + 4]) + comma)
        lines.append("    }" + ("," if r < 31 else ""))
    lines.append("};")
    lines.append("")
    lines.append("#endif /* RD_GPU_WEIGHTS_H */")
    lines.append("")

    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"[gen] Wrote {out_path} ({os.path.getsize(out_path)} bytes)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--verify", action="store_true", help="Verify packed weights against direct evaluation")
    args = ap.parse_args()

    artcnn_tex, artcnn_layers = parse_artcnn(ARTCNN_PATH)
    nnedi3_tex, neurons_y, off_y, neurons_x, off_x = parse_nnedi3(NNEDI3_PATH)

    if args.verify:
        verify_artcnn(artcnn_tex, artcnn_layers)
        verify_nnedi3(nnedi3_tex, neurons_y, off_y, neurons_x, off_x)

    write_header(artcnn_tex, nnedi3_tex, OUT_PATH)


if __name__ == "__main__":
    main()
