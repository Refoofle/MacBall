// Where the windows and the Dock are, for the window cage, surfaces and wrecking ball. Reads
// only their places, never contents. Also gives windows their knocks.
#ifndef WINDOWS_H
#define WINDOWS_H
#include <dispatch/dispatch.h>
#include <sys/types.h>
#include "ball.h"

typedef struct {
    tb_ground ground;
    pid_t owner[TB_WINDOWS];
    int active;                 // the front window of the active app, or -1
} window_map;

void windows_init(void);
// Looks everything up; skipped while an older look still runs. The Dock only when asked.
void windows_find(pid_t app, bool dock, dispatch_queue_t reply, void (^done)(const window_map *map));

// Slides the window at `was` by `by` points, no further than the edge of its screen. Windows that
// fill the screen, or that the person is dragging, stay put. Calls done when anything moved.
void windows_knock(pid_t owner, tb_rect was, tb_vec by, dispatch_queue_t reply, void (^done)(void));
// Puts back every window still standing where a knock left it.
void windows_restore(void);
#endif
