/* filter_weights: the former ports/port/tools/gen_filter_weights.py (deleted after bd9d7e3). It reads the two upstream shaders (ArtCNN_C4F16.glsl and
 * nnedi3-nns32-win8x4.hook), packs their weights into the tables of ports/port/render/rd_gpu_weights.h, writes that header,
 * and checks the packed tables against a direct evaluation of the shaders.
 *
 * The values are doubles, as the Python's floats are. The functions that can fail return false and set *err to a malloc'ed
 * message in the form "<Python exception>: <text>" (err may be NULL). Where the Python lets an exception escape, the
 * program prints that message and exits with status 1.
 *
 * Limits: the regular expressions run through pyre on bytes, so \d and \s match ASCII digits and spaces only, where the
 * Python on decoded text also takes the Unicode ones. A shader file must be valid UTF-8 (the Python's decode fails
 * otherwise) and hold no NUL byte (the C refuses it). */
#ifndef MVC2TOOLS_FILTER_WEIGHTS_H
#define MVC2TOOLS_FILTER_WEIGHTS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "util.h"

/* One Conv2D layer of ArtCNN as the Python's parsed_layers entry holds it. The dicts are arrays with a presence flag:
 * biases[og], and weights[(og, ig, kx, ky)] (4 floats in layer 0, where ig is 0, and 16 in the other layers). */
typedef struct {
    double bias[4][4];
    bool has_bias[4];
    int nbias; /* len(biases) */
    double w[4][4][3][3][16];
    bool has_w[4][4][3][3];
    int nw; /* len(weights) */
    bool relu;
} FilterWeightsArtLayer;

/* parse_artcnn's result: tex[25][145][4] and the 7 layers. */
typedef struct {
    double tex[25][145][4];
    FilterWeightsArtLayer layers[7];
} FilterWeightsArtcnn;

/* One NNEDI3 neuron: w1[8][4], w2[8][4] and b (b1, b2, 0, 0). */
typedef struct {
    double w1[8][4];
    double w2[8][4];
    double b[4];
} FilterWeightsNeuron;

/* parse_nnedi3's result: tex[32][17][4], the neurons and sample offsets of the double_y and double_x passes. An offset
 * is (dx, dy), each an integer held exactly in a double (Python's int(round(float))). */
typedef struct {
    double tex[32][17][4];
    FilterWeightsNeuron ny[32];
    double off_y[8][4][2];
    FilterWeightsNeuron nx[32];
    double off_x[8][4][2];
} FilterWeightsNnedi3;

/* struct.unpack("<f", struct.pack("<i", i))[0]: the bits of i as a float32, widened to double. */
double filter_weights_int_bits_to_float(int32_t i);

/* open(path, encoding="utf-8").read(): newlines translated as text mode does. NULL and *err on a missing or unreadable
 * file, on bytes that are not UTF-8 and on a NUL byte. Malloc'ed. */
char *filter_weights_read_text(const char *path, char **err);

/* parse_artcnn(path), and the same on a text already read (path is used only in the messages). */
bool filter_weights_parse_artcnn(const char *path, FilterWeightsArtcnn *out, char **err);
bool filter_weights_parse_artcnn_text(const char *text, const char *path, FilterWeightsArtcnn *out, char **err);

/* parse_nnedi3(path), and the same on a text already read. */
bool filter_weights_parse_nnedi3(const char *path, FilterWeightsNnedi3 *out, char **err);
bool filter_weights_parse_nnedi3_text(const char *text, FilterWeightsNnedi3 *out, char **err);

/* verify_artcnn: prints its [verify] line to out and sets *max_err (either may be NULL). False with *err on the
 * AssertionError. */
bool filter_weights_verify_artcnn(const FilterWeightsArtcnn *a, FILE *out, double *max_err, char **err);

/* eval_nnedi3(samples, neurons). False with *err where the Python raises (OverflowError of math.exp, ZeroDivisionError). */
bool filter_weights_eval_nnedi3(double samples[8][4], const FilterWeightsNeuron neurons[32], double *result, char **err);

/* verify_nnedi3: prints its [verify] line to out and sets the two errors (any of out, max_err_y, max_err_x may be NULL). */
bool filter_weights_verify_nnedi3(const FilterWeightsNnedi3 *n, FILE *out, double *max_err_y, double *max_err_x, char **err);

/* fmt_f(x): f"{x:.9g}", with ".0" added when it has no ".", "e" or "E", then "f". Malloc'ed. */
char *filter_weights_fmt_f(double x);

/* The text write_header writes ("\n".join(lines)). Malloc'ed. */
char *filter_weights_header_text(const FilterWeightsArtcnn *a, const FilterWeightsNnedi3 *n);

/* write_header(artcnn_tex, nnedi3_tex, out_path): writes the text untranslated and prints "[gen] Wrote <out_path> (<size>
 * bytes)" to out. False with *err when the file cannot be written. */
bool filter_weights_write_header(const FilterWeightsArtcnn *a, const FilterWeightsNnedi3 *n, const char *out_path, FILE *out,
                                 char **err);

#endif
