// The safety side: starts the process that moves the pointer, and kills it on
// request or when it misbehaves. Plain POSIX, and nothing here touches the mouse.
#ifndef GUARD_H
#define GUARD_H
#include <stdbool.h>
#include <sys/types.h>

#define GUARD_SILENCE 1.0    // no heartbeat for this long: frozen
#define GUARD_STARTUP 3.0    // time allowed for the first heartbeat
#define GUARD_ROLL    6.0    // rolling non-stop this long: runaway
#define GUARD_DRIFT   24.0   // the same while gravity is switched on and pulls the ball
#define GUARD_NOTES   16
#define PING_FRESH    1.0    // the mover may only roll while pings are this recent

typedef enum { GUARD_IDLE, GUARD_OK, GUARD_FROZEN, GUARD_RUNAWAY, GUARD_EXITED } guard_event;

typedef struct {
    pid_t pid, dying;
    int to, from;
    double started, beat, roll_since;
    bool heard;
    char state;              // last heartbeat: i idle, r rolling, g rolling by gravity, n no trackpad, x unknown format
    char note[48], notes[GUARD_NOTES][48];   // text the mover sends between brackets, and the full ones
    unsigned noted, read;
    size_t note_n;
    bool in_note;
} guard;

double guard_now(void);      // seconds; stands still while the Mac sleeps
void guard_init(guard *g);
bool guard_start(guard *g, const char *path, const char *arg);
void guard_kill(guard *g);   // immediate and unconditional
bool guard_send(guard *g, const char *line); // never blocks; false if it could not be sent
guard_event guard_poll(guard *g);
bool guard_note(guard *g, char out[48]);     // the next unread note, if any; old ones make room for new

// Called by the mover: exit at once if the guard disappears.
void guard_follow_parent(void);
#endif
