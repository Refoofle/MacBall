// The click sound, computed on the fly. No allocation or locks: safe on the audio thread.
#ifndef CLICK_H
#define CLICK_H
#define CLICK_VOICES 6
typedef struct { double t, freq, gain; } click_voice;
typedef struct { click_voice voice[CLICK_VOICES]; int next; unsigned noise; } click_synth;
void click_start(click_synth *c, double volume, double pitch, int heavy);
void click_render(click_synth *c, float *out, int frames, double rate);
#endif
