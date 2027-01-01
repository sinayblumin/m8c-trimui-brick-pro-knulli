// Reads the M8's sound straight from ALSA (44.1 kHz, 16 bit, stereo).
// SDL is not used for this: its buffer is only two periods long, and after an overrun SDL 3.2 prepares the
// device again but never restarts it, so the sound stops for good.
#ifndef PRO_CAPTURE_H
#define PRO_CAPTURE_H
#include <stdbool.h>
bool pro_capture_open(void);                    // false: no M8 sound card, or it is busy
int pro_capture_read(void *buf, int frames);    // never waits. Frames read, 0 = nothing yet
void pro_capture_close(void);
extern int pro_capture_overruns, pro_capture_restarts;
#endif
