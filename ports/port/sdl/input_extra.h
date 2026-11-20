/*
 * input_extra.h  Extra assignable buttons per player, independent of SDL
 */

#ifndef INPUT_EXTRA_H
#define INPUT_EXTRA_H

#include <stdint.h>

enum { INPUT_EXTRAS = 7 };
enum {
    XA_NONE, XA_LP, XA_LK, XA_HP, XA_HK, XA_A1, XA_A2,
    XA_UP_A1, XA_DOWN_A1, XA_UP_A2, XA_DOWN_A2,
    XA_DASH, XA_SJUMP,
    XA_LP_HP, XA_LK_HK, XA_LP_LK, XA_HP_HK, XA_A1_A2,
    XA_TAUNT, XA_COIN,
    XA_COUNT
};

typedef struct {
    const char* name;
    const char* label;
    uint32_t bits;
} EXTRA_ACTION;

extern const EXTRA_ACTION extra_actions[XA_COUNT];          /* name as in mvc2.cfg, label as on screen */
extern const char* const extra_slot_names[INPUT_EXTRAS];    /* "l1","r1","l2","r2","l3","r3","select" */
extern const char* const extra_slot_labels[INPUT_EXTRAS];   /* "L1","R1","L2","R2","L3","R3","SELECT" */

int extra_action_find(const char* name);                    /* index, or -1 */
uint32_t input_socd(uint32_t bits);
uint32_t extra_apply(uint32_t bits, const int held[INPUT_EXTRAS], const int action[INPUT_EXTRAS], int* coin);

#endif
