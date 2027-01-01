#include "../port/pro_map.h"
#include "../port/pro_rate.h"
#include "../port/pro_scale.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static const char *cfg(const char *n) {
  if (!strcmp(n, "BIND_A")) return "Option";
  if (!strcmp(n, "BIND_B")) return "banana";
  if (!strcmp(n, "BIND_Y")) return "shift + option";
  if (!strcmp(n, "STICK_RIGHT")) return "off";
  return NULL;
}
static void press(pro_map *m, int code, bool d) { pro_map_button(m, pro_map_code_to_button(code), d); }
static void test_map(void) {
  pro_map m; pro_map_init(&m, NULL);
  const struct { int code; int keys; } want[] = {{305,M8K_EDIT},{304,M8K_OPT},{307,M8K_OPT|M8K_EDIT},{308,0},
    {310,M8K_SHIFT},{311,M8K_PLAY},{312,M8K_SHIFT},{313,M8K_PLAY},{314,M8K_SHIFT},{315,M8K_PLAY},{316,0},{317,0},{318,0}};
  for (int i = 0; i < 13; i++) { press(&m, want[i].code, true); CHECK(pro_map_keys(&m) == want[i].keys); press(&m, want[i].code, false); CHECK(pro_map_keys(&m) == 0); }
  CHECK(pro_map_code_to_button(306) == -1 && pro_map_code_to_button(114) == -1);
  CHECK(pro_map_button(&m, -1, true) == 0);
  // two buttons on the same M8 key: releasing one keeps it held
  press(&m, 310, true); press(&m, 314, true); press(&m, 310, false); CHECK(pro_map_keys(&m) == M8K_SHIFT); press(&m, 314, false);
  // quit combo either order, nothing leaks to M8 while Menu is held
  press(&m, 316, true); CHECK(pro_map_button(&m, PB_START, true) == PRO_ACT_QUIT); CHECK(pro_map_keys(&m) == 0);
  press(&m, 316, false); press(&m, 315, false);
  press(&m, 315, true); CHECK(pro_map_button(&m, PB_MENU, true) == PRO_ACT_QUIT); press(&m, 315, false); press(&m, 316, false);
  CHECK(pro_map_button(&m, PB_R3, true) == PRO_ACT_VIEW && pro_map_button(&m, PB_R3, true) == 0);
  CHECK(!pro_map_panic_quit(&m, 5000)); CHECK(pro_map_button(&m, PB_L3, true) == PRO_ACT_REDRAW);
  CHECK(!pro_map_panic_quit(&m, 6000) && !pro_map_panic_quit(&m, 7999) && pro_map_panic_quit(&m, 8000));
  press(&m, 317, false); press(&m, 318, false); CHECK(!pro_map_panic_quit(&m, 9999));
  m.down[PB_MENU] = true; CHECK(!pro_map_panic_quit(&m, 10000)); m.down[PB_START] = true; CHECK(pro_map_panic_quit(&m, 10001)); // seen by a re-read, not an event
  m.down[PB_MENU] = m.down[PB_START] = false;
  m.hat_y = -1; m.hat_x = 1; CHECK(pro_map_keys(&m) == (M8K_UP | M8K_RIGHT)); m.hat_x = m.hat_y = 0;
  // sticks, signed and unsigned ranges, hysteresis, dominant axis
  for (int r = 0; r < 2; r++) {
    const int lo = r ? 0 : -32768, hi = r ? 255 : 32767, mid = r ? 128 : 0; const double half = (hi - (double)lo) / 2;
    for (int s = 0; s < 2; s++) for (int a = 0; a < 2; a++) { m.axis[s][a].min = lo; m.axis[s][a].max = hi; m.axis[s][a].value = mid; }
    #define AT(p) ((int)(mid + (p) * half / 100))
    pro_map_axis(&m, 0, 0, AT(50)); CHECK(pro_map_keys(&m) == 0);
    pro_map_axis(&m, 0, 0, AT(70)); CHECK(pro_map_keys(&m) == M8K_RIGHT);
    pro_map_axis(&m, 0, 0, AT(45)); CHECK(pro_map_keys(&m) == M8K_RIGHT);
    pro_map_axis(&m, 0, 1, AT(62)); CHECK(pro_map_keys(&m) == M8K_DOWN);
    pro_map_axis(&m, 0, 1, mid); pro_map_axis(&m, 0, 0, mid); CHECK(pro_map_keys(&m) == 0);
    pro_map_axis(&m, 1, 1, AT(-95)); CHECK(pro_map_keys(&m) == (M8K_SHIFT | M8K_UP)); pro_map_axis(&m, 1, 1, mid); CHECK(pro_map_keys(&m) == 0);
  }
  m.axis[0][0].min = m.axis[0][0].max = 0; pro_map_axis(&m, 0, 0, 30000); CHECK(pro_map_keys(&m) == 0);
  // staging converges in at most two sends, shift first in, last out
  for (int a = 0; a < 256; a++) for (int b = 0; b < 256; b++) {
    const uint8_t n = pro_map_stage((uint8_t)a, (uint8_t)b); CHECK(n == b || pro_map_stage(n, (uint8_t)b) == b);
  }
  CHECK(pro_map_stage(0, M8K_SHIFT | M8K_UP) == M8K_SHIFT); CHECK(pro_map_stage(M8K_SHIFT | M8K_UP, 0) == M8K_SHIFT);
  pro_map_init(&m, cfg); CHECK(m.bind[PB_A] == M8K_OPT && m.bind[PB_B] == M8K_OPT && m.bind[PB_Y] == (M8K_SHIFT | M8K_OPT) && m.stick_bind[PS_RIGHT][0] == 0);
  bool ok; pro_map_parse("", &ok); CHECK(!ok); pro_map_parse("edit+", &ok); CHECK(ok); pro_map_parse("averyveryverylongword", &ok); CHECK(!ok);
}
static void test_scale(void) {
  enum { SW = 320, SH = 240, DW = 1024, DH = 768 };
  uint32_t *src = malloc(4 * SW * SH), *dst = malloc(4 * (DW + 8) * (DH + 1)), *two = malloc(4 * (DW + 8) * (DH + 1));
  srand(1);
  for (int full = 0; full < 2; full++) {
    for (int i = 0; i < SW * SH; i++) src[i] = (uint32_t)rand() & 0xFFFFFF;
    for (int i = 0; i < (DW + 8) * (DH + 1); i++) dst[i] = two[i] = 0x12345678;
    pro_scaler *s = pro_scaler_create(SW, SH, DW, DH, full); int x, y, w, h; pro_scaler_rect(s, &x, &y, &w, &h);
    CHECK(full ? (w == 1024 && h == 768 && x == 0 && y == 0) : (w == 960 && h == 720 && x == 32 && y == 24));
    CHECK(pro_scaler_draw(s, src, 4 * SW, (uint8_t *)dst, 4 * (DW + 8), 0xABCDEF) == h);
    int bad = 0;
    for (int j = 0; j < DH + 1; j++) for (int i = 0; i < DW + 8; i++) {
      const uint32_t v = dst[j * (DW + 8) + i];
      if (i >= DW || j >= DH) bad += v != 0x12345678;                 // never writes outside
      else if (!full) { const bool in = i >= 32 && i < 992 && j >= 24 && j < 744;
        bad += v != (in ? (src[(j - 24) / 3 * SW + (i - 32) / 3] | 0xFF000000u) : 0xFFABCDEF); }
      else for (int c = 0; c < 24; c += 8) {                          // reference: exact area average
        double sum = 0; const double x0 = i * .3125, y0 = j * .3125;
        for (int yy = (int)y0; yy < SH && yy < y0 + .3125; yy++) for (int xx = (int)x0; xx < SW && xx < x0 + .3125; xx++)
          sum += ((src[yy * SW + xx] >> c) & 255) * (fmin(xx + 1, x0 + .3125) - fmax(xx, x0)) * (fmin(yy + 1, y0 + .3125) - fmax(yy, y0));
        bad += fabs(sum / (.3125 * .3125) - ((v >> c) & 255)) > 2.0; }
    }
    CHECK(bad == 0);
    CHECK(pro_scaler_draw(s, src, 4 * SW, (uint8_t *)dst, 4 * (DW + 8), 0xABCDEF) == 0);
    for (int k = 0; k < 200; k++) {                                   // incremental == full redraw
      const int row = rand() % SH; for (int i = 0; i < SW; i++) src[row * SW + i] = (uint32_t)rand() & 0xFFFFFF;
      if (k % 50 == 7) pro_scaler_invalidate(s);
      const int n = pro_scaler_draw(s, src, 4 * SW, (uint8_t *)dst, 4 * (DW + 8), 0xABCDEF + (uint32_t)k / 90); CHECK(n > 0 && (k % 50 == 7 || n <= 6)); }
    pro_scaler *t = pro_scaler_create(SW, SH, DW, DH, full); pro_scaler_draw(t, src, 4 * SW, (uint8_t *)two, 4 * (DW + 8), 0xABCDEF + 2);
    CHECK(memcmp(dst, two, 4 * (DW + 8) * (DH + 1)) == 0);
    clock_t c = clock(); for (int k = 0; k < 200; k++) { pro_scaler_invalidate(t); pro_scaler_draw(t, src, 4 * SW, (uint8_t *)two, 4 * (DW + 8), 0); }
    printf("  %s full redraw %.2f ms on this Mac\n", full ? "full " : "crisp", (clock() - c) * 1000.0 / CLOCKS_PER_SEC / 200);
    pro_scaler_destroy(s); pro_scaler_destroy(t);
  }
  CHECK(pro_scaler_create(320, 240, 200, 200, false) == NULL); free(src); free(dst); free(two);
}
// One hour of bursty capture and playback with mismatched clocks.
static void test_rate(void) {
  const int B = 512; const double ppm[] = {-1000, -300, -50, 0, 50, 300, 1000};
  for (int fixed = 0; fixed < 2; fixed++) for (int k = 0; k < 7; k++) {
    pro_rate r; pro_rate_init(&r, B * 1.5 + 256); double q = B * 1.5 + 256, tin = 0, tout = .004, t = 0, lo = 1e9, hi = 0, rmin = 2, rmax = 0; int dry = 0; srand(2);
    while (t < 3600) {
      const double step = .0015 + .001 * (rand() % 100) / 100; t += step;
      while (tin < t) { q += B; tin += B / (44100.0 * (1 + ppm[k] * 1e-6)); }
      while (tout < t) { const double need = B * 44100.0 / 48000 * r.ratio; if (q < need) { dry++; q = B; } q -= need; tout += B / 48000.0; }
      pro_rate_update(&r, q, step); if (fixed) r.ratio = 1;
      if (t > 60) { lo = fmin(lo, q); hi = fmax(hi, q); rmin = fmin(rmin, r.ratio); rmax = fmax(rmax, r.ratio); }
    }
    printf("  %-9s %+5.0f ppm: dropouts %d, queue %4.0f..%5.0f ms, pitch wobble %.2f cents\n", fixed ? "no-fix" : "corrected", ppm[k], dry, lo / 44.1, hi / 44.1, 1200 * log2(rmax / rmin));
    if (!fixed) { CHECK(dry == 0); CHECK(hi < 3.5 * B); CHECK(1200 * log2(rmax / rmin) < 1.5); CHECK(fabs((rmax + rmin) / 2 - 1 - ppm[k] * 1e-6) < 4e-4); }
  }
}
int main(void) { test_map(); test_scale(); test_rate(); printf("%d checks, %d failed\n", checks, fails); return fails != 0; }
