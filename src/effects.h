// Haptic pulses and click sounds. Both run on their own queues: if the motor or the
// sound system is slow or hangs, clicks are skipped and nothing else notices.
#ifndef EFFECTS_H
#define EFFECTS_H
#include <stdbool.h>
void effects_init(void);
void effects_open(void *multitouch_library, void *trackpad);
void effects_play(int haptics, double volume, double pitch, bool heavy);
void effects_rest(void);     // call now and then; lets the sound output sleep when idle
#endif
