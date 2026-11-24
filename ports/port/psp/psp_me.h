/* psp_me.h  The Media Engine, the PSP's second CPU, as a worker for one job at a time. */
#ifndef PSP_ME_H
#define PSP_ME_H

#include <stdint.h>

/* the ME taken from the firmware and started; 1 if it answers. Its code must be built -G0, use no syscalls and no
   VFPU, and write only memory the main CPU leaves alone until the job is done. */
int psp_me_start(void);

/* the same worker as a thread of the main CPU's, below the caller's priority (for PPSSPP, which doesn't run the ME) */
int psp_me_start_thread(void);

/* f(arg) run on the ME; 0 if the ME isn't ours. The main CPU's data cache is written back first. */
int psp_me_post(void (*f)(void*), void* arg);

/* up to us microseconds for the job posted last; 1 when it is done (and always when the ME isn't ours) */
int psp_me_wait(uint32_t us);

/* the ME stopped; with firmware_back, the firmware's own ME code started again and called once: how long that took
   in microseconds; -1 if its code didn't start, and if it didn't answer -2 (the call not found), -3 (no thread for
   it) or -4 (no answer in 0.5 s). Only after an answer is the power switch let go: the firmware's sleep waits on
   that code */
int psp_me_stop(int firmware_back);

/* at a frame's end: a sleep asked for gives the ME back to the firmware and, once its code answers, lets the PSP
   sleep (otherwise the switch stays held off); after waking the ME is taken again. 1 if the ME is ours after it. */
int psp_me_frame(void);

int psp_me_ours(void);
int psp_me_sleep_asked(void);   /* psp_me_frame will give the ME back for a sleep */
void psp_me_hold(void);         /* the ME held in reset, our code off it (an exit whose give-back didn't end) */

/* with on, psp_me_frame keeps the ME and the power switch held off when a sleep is asked for: the PSP doesn't sleep
   while the game runs */
void psp_me_refuse_sleep(int on);

/* what the last sleep's psp_me_stop(1) gave */
int psp_me_given_back(void);

#endif
