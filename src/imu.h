// The MacBook's built-in motion sensor. Apple has no public way to read it, so a macOS update
// can break this. It needs no special rights. On its own thread: nothing here can hold up a roll.
#ifndef IMU_H
#define IMU_H
#include <stdbool.h>
#include <dispatch/dispatch.h>
// Readings in g, about 125 a second, delivered on the queue.
void imu_init(dispatch_queue_t reply, void (^reading)(double t, double x, double y, double z));
void imu_run(bool on);
void imu_rest(void);        // puts the sensor back to sleep; also for when the mover was killed
#endif
