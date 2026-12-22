/* SOLFEGGIO WINDOW - the screen's backlight. The Brick's brightness is noted in .light-was before
 * it is touched and put back when the screen wakes, when the app ends, and (by launch.sh, with
 * "solfeggio --light-back") even if the app stops unexpectedly. */
#ifndef SOL_LIGHT_H
#define SOL_LIGHT_H
void light_start(void);
void light_set(int level);     /* LIGHT_OFF, LIGHT_DIM, LIGHT_ON (ui.h) */
void light_back(void);         /* to how it was found */
#endif
