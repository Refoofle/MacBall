// Finds buttons, links and other clickable things near a point, for the button magnet.
// Asks other apps through Accessibility, reading only what kind of thing is there, whether
// it is enabled and where it is; never its text. Other apps can be slow to answer, so this
// runs on its own queue with a time limit, and a missing answer changes nothing.
#ifndef BUTTONS_H
#define BUTTONS_H
#include <dispatch/dispatch.h>
#include "ball.h"
#define BUTTONS_MAX 24
void buttons_init(void);
// An early search (finger still down) is skipped while another runs. The final one, at
// lift-off, cuts any older search short; that one still hands over what it found so far.
void buttons_find(tb_vec near, double reach, bool final, dispatch_queue_t reply, void (^done)(const tb_rect *found, int n));
#endif
