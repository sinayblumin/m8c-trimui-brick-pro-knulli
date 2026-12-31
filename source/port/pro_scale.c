#include "pro_scale.h"
#include <stdlib.h>
#include <string.h>

#define OPAQUE 0xFF000000u
typedef struct { int a, b; unsigned wb; } span; // out = a*(256-wb) + b*wb

struct pro_scaler {
  int sw, sh, dw, dh, ox, oy, w, h;
  span *col, *row;
  uint32_t *prev, *line[2], *out;
  int line_src[2];
  uint8_t *changed;
  bool valid;
  uint32_t border;
};

// Each output pixel covers sn/dn of a source pixel, so it touches at most two of them.
static void make_spans(span *s, int sn, int dn) {
  for (int i = 0; i < dn; i++) {
    const long long lo = (long long)i * sn, hi = lo + sn; // in units of 1/dn source pixel
    const int a = (int)(lo / dn);
    const long long edge = (long long)(a + 1) * dn;
    s[i].a = a;
    s[i].b = a + 1 < sn ? a + 1 : a;
    s[i].wb = hi > edge ? (unsigned)(((hi - edge) * 256 + sn / 2) / sn) : 0;
  }
}

pro_scaler *pro_scaler_create(int sw, int sh, int dw, int dh, bool full) {
  if (sw <= 0 || sh <= 0 || dw < sw || dh < sh) return NULL;
  pro_scaler *s = calloc(1, sizeof(*s));
  if (!s) return NULL;
  s->sw = sw; s->sh = sh; s->dw = dw; s->dh = dh;
  if (full) {
    s->w = dw; s->h = (int)((long long)sh * dw / sw);
    if (s->h > dh) { s->h = dh; s->w = (int)((long long)sw * dh / sh); }
  } else {
    const int k = dw / sw < dh / sh ? dw / sw : dh / sh;
    s->w = sw * k; s->h = sh * k;
  }
  s->ox = (dw - s->w) / 2; s->oy = (dh - s->h) / 2;
  s->col = malloc(sizeof(span) * (size_t)s->w);
  s->row = malloc(sizeof(span) * (size_t)s->h);
  s->prev = malloc(4u * (size_t)sw * (size_t)sh);
  s->changed = malloc((size_t)sh);
  s->line[0] = malloc(4u * (size_t)dw); s->line[1] = malloc(4u * (size_t)dw);
  s->out = malloc(4u * (size_t)dw);
  if (!s->col || !s->row || !s->prev || !s->changed || !s->line[0] || !s->line[1] || !s->out) {
    pro_scaler_destroy(s);
    return NULL;
  }
  make_spans(s->col, sw, s->w);
  make_spans(s->row, sh, s->h);
  return s;
}

void pro_scaler_destroy(pro_scaler *s) {
  if (!s) return;
  free(s->col); free(s->row); free(s->prev); free(s->changed);
  free(s->line[0]); free(s->line[1]); free(s->out); free(s);
}

void pro_scaler_invalidate(pro_scaler *s) { if (s) s->valid = false; }

void pro_scaler_rect(const pro_scaler *s, int *x, int *y, int *w, int *h) {
  *x = s->ox; *y = s->oy; *w = s->w; *h = s->h;
}

static inline uint32_t mix(uint32_t a, uint32_t b, unsigned wb) {
  const uint32_t rb = ((a & 0xFF00FF) * (256 - wb) + (b & 0xFF00FF) * wb + 0x800080) >> 8;
  const uint32_t g = ((a & 0x00FF00) * (256 - wb) + (b & 0x00FF00) * wb + 0x008000) >> 8;
  return OPAQUE | (rb & 0xFF00FF) | (g & 0x00FF00);
}

static const uint32_t *expanded(pro_scaler *s, int y) {
  if (s->line_src[0] == y) return s->line[0];
  if (s->line_src[1] == y) return s->line[1];
  const int slot = s->line_src[0] < s->line_src[1] ? 0 : 1; // rows go downwards: drop the older
  const uint32_t *in = s->prev + (size_t)y * (size_t)s->sw;
  uint32_t *o = s->line[slot];
  for (int x = 0; x < s->w; x++) {
    const span c = s->col[x];
    o[x] = c.wb ? mix(in[c.a], in[c.b], c.wb) : (in[c.a] | OPAQUE);
  }
  s->line_src[slot] = y;
  return o;
}

static void fill(uint8_t *dst, size_t pitch, int x, int y, int w, int h, uint32_t *tmp, uint32_t c) {
  if (w <= 0) return;
  for (int i = 0; i < w; i++) tmp[i] = c | OPAQUE;
  for (int j = y; j < y + h; j++) memcpy(dst + (size_t)j * pitch + (size_t)x * 4, tmp, (size_t)w * 4);
}

int pro_scaler_draw(pro_scaler *s, const uint32_t *src, size_t sp, uint8_t *dst, size_t dp,
                    uint32_t border) {
  const size_t rb = (size_t)s->sw * 4;
  for (int y = 0; y < s->sh; y++) {
    const uint8_t *in = (const uint8_t *)src + (size_t)y * sp;
    uint32_t *keep = s->prev + (size_t)y * (size_t)s->sw;
    s->changed[y] = !s->valid || memcmp(keep, in, rb) != 0;
    if (s->changed[y]) memcpy(keep, in, rb);
  }
  if (!s->valid || s->border != border) {
    fill(dst, dp, 0, 0, s->dw, s->oy, s->out, border);
    fill(dst, dp, 0, s->oy + s->h, s->dw, s->dh - s->oy - s->h, s->out, border);
    fill(dst, dp, 0, s->oy, s->ox, s->h, s->out, border);
    fill(dst, dp, s->ox + s->w, s->oy, s->dw - s->ox - s->w, s->h, s->out, border);
    s->border = border;
  }
  s->valid = true;
  s->line_src[0] = s->line_src[1] = -1;
  int written = 0;
  for (int y = 0; y < s->h; y++) {
    const span r = s->row[y];
    if (!s->changed[r.a] && !(r.wb && s->changed[r.b])) continue;
    const uint32_t *line = expanded(s, r.a);
    if (r.wb) {
      const uint32_t *next = expanded(s, r.b);
      for (int x = 0; x < s->w; x++) s->out[x] = mix(line[x], next[x], r.wb);
      line = s->out;
    }
    memcpy(dst + (size_t)(s->oy + y) * dp + (size_t)s->ox * 4, line, (size_t)s->w * 4);
    written++;
  }
  return written;
}
