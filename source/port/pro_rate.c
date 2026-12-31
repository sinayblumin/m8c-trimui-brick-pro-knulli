#include "pro_rate.h"
#define KP 0.10
#define KI 0.0025
#define LIMIT 0.004 // 0.4 % = under 7 cents, far beyond any healthy crystal error

static double clamp(double v, double m) { return v > m ? m : v < -m ? -m : v; }

void pro_rate_init(pro_rate *r, double target) {
  r->target = target; r->avg = target; r->integral = 0; r->ratio = 1; r->primed = 0;
}

double pro_rate_update(pro_rate *r, double queued, double dt) {
  if (dt <= 0) return r->ratio;
  if (dt > 0.1) dt = 0.1;
  r->avg += (queued - r->avg) * (dt / (dt + 0.7)); // audio arrives in bursts: look at the average
  const double err = (r->avg - r->target) / 44100.0;
  r->integral = clamp(r->integral + KI * err * dt, LIMIT);
  r->ratio = 1.0 + clamp(KP * err + r->integral, LIMIT);
  return r->ratio;
}
