/*
 * training_measure.h  Part 5 headless frame-data measurement (--measure-movelist <jobs.txt> <out.txt>)
 *
 * Reads the MVC2MJOB 1 manifest that tools/c/build/gen_movelists writes, boots canonical training once per character
 * (P1 = the character under test, P2 = Ryu as the reference defender), runs every job through the real game with
 * the Part 3 frame meter (frame_meter.c) and the Part 4 scripted dummy, and writes an MVC2MRES 1 file.
 */

#ifndef MVC2_TRAINING_MEASURE_H
#define MVC2_TRAINING_MEASURE_H

/* Returns 0 when the results file was written (individual jobs may still report a failure status), non-zero otherwise. */
int training_measure_run_cli(const char* jobs_path, const char* out_path);

#endif
