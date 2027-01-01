// The adjustable settings, and the text protocol that carries them to the mover.
#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdbool.h>
#include <stddef.h>

enum { SET_SPEED, SET_ROLL, SET_SENSITIVITY, SET_SPACING, SET_HAPTICS, SET_VOLUME, SET_PITCH, SET_MAGNET,
       SET_BALL, SET_BOUNCE, SET_NEXT, SET_GLOW, SET_CATCH, SET_LEARN, SET_ACTIVE,
       SET_CAGE, SET_SPIRAL, SET_HOLE, SET_BAND, SET_TRAIL, SET_IMPACT, SET_GRAVITY, SET_PULL, SET_NUDGE,
       SET_SURFACES, SET_WRECK, SET_SLAP, SET_SHAKE, SET_COUNT };
enum { GRAVITY_OFF, GRAVITY_DOWN, GRAVITY_TILT };
typedef struct { const char *key; double min, max, def; } set_range;
extern const set_range SET_RANGE[SET_COUNT];

typedef struct { double v[SET_COUNT]; } settings;

settings settings_defaults(void);
double settings_clamp(int which, double value);
size_t settings_encode(const settings *s, char *out, size_t size);   // "S 1000 500 ...\n"
bool settings_whole(int which);                                     // takes only whole numbers
bool settings_decode(const char *line, settings *s);                 // all or nothing

// Splits incoming bytes into lines; over-long lines are dropped whole.
typedef struct { char text[256]; size_t n; bool skip; } line_reader;
bool line_feed(line_reader *r, char c);                              // true when r->text is a full line
#endif
