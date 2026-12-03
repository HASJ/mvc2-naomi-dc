#ifndef MVC2EDITOR_KEY_EVENT_FIXTURE_H
#define MVC2EDITOR_KEY_EVENT_FIXTURE_H

#include "tkc.h"

/* Run a suite that needs real Tk focus without using the user's desktop. */
void key_event_suite(void (*suite)(void));
Tkc *key_event_open_tk(char **error);
void key_event_send(Tkc *tk, const char *widget, const char *sequence);
void key_event_check_keypad_enter(Tkc *tk, const char *widget);

#endif
