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
};

settings settings_defaults(void) {
    settings s;
    for (int i = 0; i < SET_COUNT; i++) s.v[i] = SET_RANGE[i].def;
    return s;
}

double settings_clamp(int i, double x) {
    if (!isfinite(x)) return SET_RANGE[i].def;
    x = fmin(fmax(x, SET_RANGE[i].min), SET_RANGE[i].max);
    return i == SET_HAPTICS ? round(x) : x;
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
