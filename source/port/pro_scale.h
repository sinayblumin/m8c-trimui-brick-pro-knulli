// Pure 32-bit upscaler with changed-row tracking. No I/O, unit tested.
#ifndef PRO_SCALE_H
#define PRO_SCALE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct pro_scaler pro_scaler;
// full=false: largest whole-number scale, centred. full=true: fill keeping aspect, edges area-averaged.
pro_scaler *pro_scaler_create(int sw, int sh, int dw, int dh, bool full);
void pro_scaler_destroy(pro_scaler *s);
void pro_scaler_invalidate(pro_scaler *s);
// Writes only rows whose source changed. Returns rows written.
int pro_scaler_draw(pro_scaler *s, const uint32_t *src, size_t src_pitch, uint8_t *dst,
                    size_t dst_pitch, uint32_t border);
void pro_scaler_rect(const pro_scaler *s, int *x, int *y, int *w, int *h);
#endif
