#include "../src/click.h"
#include "../src/learn.h"
#include "../src/settings.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
#define OK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void) {
    settings a = settings_defaults(), b = a; char s[256]; line_reader r = {0};
    OK(a.v[SET_MAGNET] == 0);                                                          // off unless asked for
    a.v[SET_SPEED] = 1.75; a.v[SET_HAPTICS] = 6; a.v[SET_VOLUME] = 0; a.v[SET_SPACING] = 123;
    size_t n = settings_encode(&a, s, sizeof s); OK(n > 0 && n < sizeof r.text && s[n - 1] == '\n');
    int lines = 0; for (size_t i = 0; i < n; i++) if (line_feed(&r, s[i])) { lines++; OK(settings_decode(r.text, &b)); }
    OK(lines == 1); for (int i = 0; i < SET_COUNT; i++) OK(fabs(a.v[i] - b.v[i]) < .001);
    for (int i = 0; i < SET_COUNT; i++) a.v[i] = i % 2 ? NAN : 1e300;                // nonsense is pulled into range
    OK(settings_encode(&a, s, sizeof s) > 0); s[strlen(s) - 1] = 0; OK(settings_decode(s, &b));
    for (int i = 0; i < SET_COUNT; i++) OK(b.v[i] >= SET_RANGE[i].min && b.v[i] <= SET_RANGE[i].max);
    settings keep = b; const char *bad[] = {"", "S", "S 1 2", "S 1 2 3 4 5 6 7", "S 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29", "S a b c d e f g h", "X 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28"};
    for (int i = 0; i < 7; i++) OK(!settings_decode(bad[i], &b)); OK(!memcmp(&keep, &b, sizeof b));
    OK(settings_encode(&a, s, 10) == 0);
    srand(2); for (long i = 0; i < 3000000; i++) if (line_feed(&r, "S .-0123456789\nF"[rand() % 17]) && settings_decode(r.text, &b))
        for (int k = 0; k < SET_COUNT; k++) OK(b.v[k] >= SET_RANGE[k].min && b.v[k] <= SET_RANGE[k].max);
    r = (line_reader){0}; for (int i = 0; i < 500; i++) OK(!line_feed(&r, 'S')); OK(!line_feed(&r, '\n')); OK(!line_feed(&r, '.')); OK(line_feed(&r, '\n') && !strcmp(r.text, "."));

    static learned l; uint64_t k = learn_hash("a"), other = learn_hash("b"); OK(k != other);
    learn_click(&l, k); learn_click(&l, k); OK(learn_favour(&l, k) == 0); learn_click(&l, k); OK(learn_favour(&l, k) > 0 && learn_favour(&l, other) == 0);
    double f = learn_favour(&l, k); for (int i = 0; i < 100; i++) learn_click(&l, k); OK(learn_favour(&l, k) > f && learn_favour(&l, k) < 1);
    for (int i = 0; i < 1000; i++) { char t[16]; snprintf(t, sizeof t, "x%d", i); learn_click(&l, learn_hash(t)); }
    OK(l.n == LEARN_MAX); learn_set(&l, 7, NAN); learn_set(&l, 7, -1); OK(learn_favour(&l, 7) == 0); learn_set(&l, 7, 1e9); OK(learn_favour(&l, 7) < 1);

    click_synth c = {0}; float buf[512]; double peak[3] = {0};
    for (int k = 0; k < 3; k++) {
        click_start(&c, k / 2.0, .5, 0);
        for (int j = 0; j < 4; j++) { click_render(&c, buf, 512, 48000); for (int i = 0; i < 512; i++) { OK(isfinite(buf[i])); peak[k] = fmax(peak[k], fabsf(buf[i])); } }
        click_render(&c, buf, 512, 48000); for (int i = 0; i < 512; i++) OK(buf[i] == 0);   // silent again
    }
    OK(peak[0] == 0 && peak[1] > .02 && peak[2] > peak[1] && peak[2] < 1);
    for (int i = 0; i < 5000; i++) { click_start(&c, 1, 1, i % 2); click_render(&c, buf, 64, 48000); for (int k = 0; k < 64; k++) OK(fabsf(buf[k]) <= 1); }
    puts(fails ? "SETTINGS TESTS FAILED" : "settings and sound tests passed");
    return fails != 0;
}
