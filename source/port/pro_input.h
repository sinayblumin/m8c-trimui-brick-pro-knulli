#ifndef PRO_INPUT_H
#define PRO_INPUT_H
#include "common.h"
#include <stdint.h>
void pro_input_init(void);
// Waits until deadline_ns (SDL_GetTicksNS clock), sending button changes to the M8 the moment they arrive.
void pro_input_wait(struct app_context *ctx, uint64_t deadline_ns);
void pro_input_close(void);
#endif
