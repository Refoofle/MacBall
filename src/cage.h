// Where the active window is, for the window cage. Reads only window places, never contents.
#ifndef CAGE_H
#define CAGE_H
#include <dispatch/dispatch.h>
#include <sys/types.h>
#include "ball.h"
void cage_init(void);
// Looks up the front window of this app. An empty rectangle means it has none.
void cage_find(pid_t app, dispatch_queue_t reply, void (^done)(tb_rect window));
#endif
