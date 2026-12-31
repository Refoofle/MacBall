#include "click.h"
#include <math.h>

#define LENGTH 0.030

void click_start(click_synth *c, double volume, double pitch, int heavy) {
    click_voice *v = &c->voice[c->next++ % CLICK_VOICES];
    if (c->next >= CLICK_VOICES) c->next = 0;
    v->t = 0;
    v->freq = 900 * pow(5, pitch) * (heavy ? 0.55 : 1);
    v->gain = 0.55 * volume * volume * (heavy ? 1.6 : 1);
}

void click_render(click_synth *c, float *out, int frames, double rate) {
    for (int i = 0; i < frames; i++) out[i] = 0;
    for (int k = 0; k < CLICK_VOICES; k++) {
        click_voice *v = &c->voice[k];
        for (int i = 0; i < frames && v->gain > 0; i++) {
            c->noise = c->noise * 1664525u + 1013904223u;
            double hiss = (double)c->noise / 2147483648.0 - 1;
            double body = sin(2 * M_PI * v->freq * v->t) * exp(-v->t / 0.0030);
            out[i] += (float)(v->gain * (body + 0.35 * hiss * exp(-v->t / 0.0007)));
            v->t += 1 / rate;
            if (v->t > LENGTH) v->gain = 0;
        }
    }
    for (int i = 0; i < frames; i++) out[i] = fminf(fmaxf(out[i], -1), 1);
}
