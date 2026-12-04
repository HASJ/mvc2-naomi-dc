/*
 * training_jukebox.h  The training's music jukebox: the stage's own song, or the song of another stage
 */

#ifndef MVC2_TRAINING_JUKEBOX_H
#define MVC2_TRAINING_JUKEBOX_H

/* values 0 (STAGE, the stage's own song) to MVC2_TR_JUKEBOX_SONGS (a stage's song) */
int training_jukebox_count(void);               /* the values, STAGE included */
const char* training_jukebox_label(int value);  /* "STAGE", "STAGE 1", ... */
int training_jukebox_get(void);
/* kept for the session and in mvc2.cfg (tr_jukebox, the stage's number or "stage"); plays at once when a training
   fight is up */
void training_jukebox_set(int value);
/* training has just begun: the game gets the pick, so the fight's music is the pick's from its load on */
void training_jukebox_sync(void);

#endif
