// Finds buttons, links and other clickable things, for the button magnet and the next-button flick.
// Asks other apps through Accessibility, reading only what kind of thing is there, whether
// it is enabled and where it is; never its text. Other apps can be slow to answer, so this
// runs on its own queue with a time limit, and a missing answer changes nothing.
#ifndef BUTTONS_H
#define BUTTONS_H
#include <dispatch/dispatch.h>
#include "ball.h"
#define BUTTONS_MAX 24
void buttons_init(void);
// Looks at these places in this order; at most TB_SPOTS_MAX. An early search (finger still
// down) is skipped while another runs. The final one, at lift-off, cuts any older search
// short; that one still hands over what it found so far.
void buttons_find(const tb_vec *spots, int count, bool final, dispatch_queue_t reply, void (^done)(const tb_button *found, int n));

// Learned targets, off until switched on. Remembers how often each button is clicked, under a
// scrambled number made from its app, kind, developer's identifier and place in its window.
void buttons_learn(bool on);
void buttons_clicked(tb_vec at);
void buttons_forget(void);
#endif
