/* monocypher_ed25519: part of Monocypher 4.0.2 (tools/c/third_party/monocypher, vendored unchanged from
 * https://monocypher.org/download/monocypher-4.0.2.tar.gz, whose SHA-512 is bf275d4c...dc084714), compiled into the
 * library through this file, so the CMake glob of the lib folder builds it with no change to CMakeLists.txt. The
 * warnings of this project's flags are turned off for its code, which is not ours to change. Monocypher's two .c files
 * share static names, so each has its own wrapper. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wstrict-prototypes"
#pragma GCC diagnostic ignored "-Wmissing-prototypes"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "../third_party/monocypher/monocypher-ed25519.c"
#pragma GCC diagnostic pop
