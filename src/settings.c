#include "settings.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

const set_range SET_RANGE[SET_COUNT] = {
    [SET_SPEED]       = {"speed",       0.5, 2.0, 1.0},   // multiplies the flick
    [SET_ROLL]        = {"roll",        0.0, 1.0, 0.5},   // short to long
    [SET_SENSITIVITY] = {"sensitivity", 0.0, 1.0, 0.5},   // how gentle a flick may be
    [SET_SPACING]     = {"spacing",     10,  200, 40},    // points between clicks
    [SET_HAPTICS]     = {"haptics",     0,   6,   2},     // trackpad strength step, 0 = off
    [SET_VOLUME]      = {"volume",      0.0, 1.0, 0.4},   // 0 = off
    [SET_PITCH]       = {"pitch",       0.0, 1.0, 0.5},
    [SET_MAGNET]      = {"magnet",      0.0, 1.0, 0.0},   // 0 = off
    [SET_BALL]        = {"ball",        0,   3,   0},     // a tb_kind
    [SET_BOUNCE]      = {"bounce",      0.0, 1.0, 0.0},   // 0 = slide along screen edges
    [SET_NEXT]        = {"next",        0.0, 1.0, 0.0},   // 0 = off; how strong a "small flick" may be
    [SET_GLOW]        = {"glow",        0,   1,   1},     // show the button the ball is heading for
    [SET_CATCH]       = {"catch",       0,   6,   2},     // tap when the ball stops on a button, 0 = off
    [SET_LEARN]       = {"learn",       0,   1,   0},     // favour buttons that are clicked often
    [SET_ACTIVE]      = {"active",      0,   1,   1},     // 0 = leave this app alone
    [SET_CAGE]        = {"cage",        0,   1,   0},     // a roll stays inside the active window
    [SET_SPIRAL]      = {"spiral",      0,   4,   0},     // times around the target before landing
    [SET_HOLE]        = {"hole",        0,   4,   0},     // a tb_corner
    [SET_BAND]        = {"band",        0,   1,   0},     // slingshot with Control and Option held
    [SET_TRAIL]       = {"trail",       0,   1,   0},
    [SET_IMPACT]      = {"impact",      0,   1,   0},     // sparks, ripple and thud
    [SET_GRAVITY]     = {"gravity",     0,   2,   0},     // GRAVITY_...
    [SET_PULL]        = {"pull",        0.0, 1.0, 0.4},   // how strong gravity is
    [SET_NUDGE]       = {"nudge",       0.0, 1.0, 0.0},   // flick the laptop; how gently, 0 = off
    [SET_SURFACES]    = {"surfaces",    0,   1,   0},     // ice, sand and a rubber Dock
    [SET_WRECK]       = {"wreck",       0,   1,   0},     // hard hits move windows
    [SET_SLAP]        = {"slap",        0.0, 1.0, 0.0},   // stops the ball; how gently, 0 = off
    [SET_SHAKE]       = {"shake",       0,   1,   0},     // bursts into little balls
};

settings settings_defaults(void) {
    settings s;
    for (int i = 0; i < SET_COUNT; i++) s.v[i] = SET_RANGE[i].def;
    return s;
}

bool settings_whole(int i) {
    return (i >= SET_ACTIVE && i <= SET_GRAVITY) || i == SET_HAPTICS || i == SET_CATCH || i == SET_BALL || i == SET_GLOW || i == SET_LEARN ||
           i == SET_SURFACES || i == SET_WRECK || i == SET_SHAKE;
}

double settings_clamp(int i, double x) {
    if (!isfinite(x)) return SET_RANGE[i].def;
    x = fmin(fmax(x, SET_RANGE[i].min), SET_RANGE[i].max);
    return settings_whole(i) ? round(x) : x;
}

// Whole thousandths, so number formatting never depends on the system language.
size_t settings_encode(const settings *s, char *out, size_t size) {
    size_t n = (size_t)snprintf(out, size, "S");
    for (int i = 0; i < SET_COUNT && n < size; i++)
        n += (size_t)snprintf(out + n, size - n, " %ld", lround(settings_clamp(i, s->v[i]) * 1000));
    if (n + 1 >= size) return 0;
    out[n++] = '\n';
    out[n] = 0;
    return n;
}

bool settings_decode(const char *p, settings *s) {
    settings got;
    if (*p++ != 'S') return false;
    for (int i = 0; i < SET_COUNT; i++) {
        char *end;
        long x = strtol(p, &end, 10);
        if (end == p) return false;
        got.v[i] = settings_clamp(i, (double)x / 1000);
        p = end;
    }
    if (*p) return false;
    *s = got;
    return true;
}

bool line_feed(line_reader *r, char c) {
    if (c == '\n') {
        bool ok = !r->skip;
        r->text[ok ? r->n : 0] = 0;
        r->n = 0;
        r->skip = false;
        return ok;
    }
    if (r->n + 1 >= sizeof r->text) r->skip = true;
    else r->text[r->n++] = c;
    return false;
}
