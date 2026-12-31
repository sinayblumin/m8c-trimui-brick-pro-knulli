// Pure clock-drift control: keeps the playback queue at a steady depth. Unit tested.
#ifndef PRO_RATE_H
#define PRO_RATE_H
typedef struct { double target, avg, integral, ratio; int primed; } pro_rate;
void pro_rate_init(pro_rate *r, double target_frames);
// queued: frames waiting at 44.1 kHz; dt: seconds since last call. Returns playback speed ratio.
double pro_rate_update(pro_rate *r, double queued, double dt);
#endif
