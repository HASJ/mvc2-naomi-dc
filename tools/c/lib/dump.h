/* The text dumps that prove a C module writes what its Python module does. Each function writes
 * its files into opts->out_dir and returns 0 on success. */
#ifndef MVC2TOOLS_DUMP_H
#define MVC2TOOLS_DUMP_H

typedef struct {
    const char *root;    /* the repo root */
    const char *out_dir; /* where the dump files go */
    const char *chars;   /* NULL for all 59 characters, else a comma list like "00,1c,3a" */
} DumpOpts;

int dump_csrc(const DumpOpts *opts);
int dump_cdata(const DumpOpts *opts);
int dump_pldat(const DumpOpts *opts);
int dump_walk(const DumpOpts *opts); /* the walker sweep over the .c files of src: walk/sweep/<stem>.txt (see dump_walk.c) */
int dump_throw(const DumpOpts *opts); /* the throw_states sweep over the s_plXX.c files: throw/sweep/<stem>.txt (see dump_throw.c) */
int dump_catalog1(const DumpOpts *opts); /* the move_catalog part-1 sweep over the character .c files of src: catalog1/sweep/<stem>.txt (see dump_catalog1.c) */
int dump_catalog2(const DumpOpts *opts); /* build_catalog for each character, without and with the override files: catalog2/plain|ovr/charXX.txt (see dump_catalog2.c) */
int dump_groups(const DumpOpts *opts); /* state_groups from the source alone: groups/sweep/global.txt and charXX.txt (see dump_groups.c) */

#endif
