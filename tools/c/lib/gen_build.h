/* Construct the movelist pages consumed by the generator's writers. */
#ifndef MVC2TOOLS_GEN_BUILD_H
#define MVC2TOOLS_GEN_BUILD_H

#include "frame_data.h"
#include "gen_page.h"
#include "move_catalog.h"

typedef struct {
    char *display, *measure; /* owned by the caller */
} GenBuildInput;

bool gen_build_is_button(const char *command);
GenBuildInput gen_build_input_for(const char *command, const char *version, bool hyper);
char *gen_build_combine_inputs(const char *command, const StrList *alternatives);
char *gen_build_setup_for(const char *command, bool air, bool hyper, const char *distance, bool high);
bool gen_build_presses_in_move(const char *input);

typedef struct {
    const char *root, *disc;
    const FdI64Map *ref_damage;
    const BounceVec *bounce;
} GenBuildOptions;

/* NULL data/catalog/overrides use the character binary, a fresh catalogue, and the tracked override file. */
bool gen_build_page(const GenBuildOptions *options, int64_t character, const FdPlDatCharData *data,
                    const McCatalog *catalog, const PyJson *overrides, GenCharPage *out, char **error);
bool gen_build_refill(const GenBuildOptions *options, const FdPlDatCharData *data, const GenRow *row,
                      GenRow *out, char **error);

#endif
