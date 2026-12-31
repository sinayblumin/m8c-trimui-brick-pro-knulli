// Reads the Brick Pro's controller straight from the kernel (evdev).
#include "pro_input.h"
#include "backends/m8.h"
#include "pro_fb.h"
#include "pro_map.h"

#include <SDL3/SDL.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define STAGE_NS (20 * SDL_NS_PER_MS)
static pro_map map;
static int fd = -1;
static uint64_t next_scan_ns, next_sync_ns, stage_until_ns;
static uint8_t sent;
static bool sent_known, dropped;
static const int STICK_AXES[PS_COUNT][2] = {{ABS_X, ABS_Y}, {ABS_RX, ABS_RY}};

static const char *lookup(const char *name) { return SDL_getenv(name); }

static bool has_bit(const unsigned long *bits, int n) {
  return (bits[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long)))) & 1UL;
}

static void release_all(void) {
  for (int i = 0; i < PB_COUNT; i++) map.down[i] = false;
  for (int s = 0; s < PS_COUNT; s++) map.stick_dir[s] = -1;
  map.hat_x = map.hat_y = 0;
}

static void apply_actions(struct app_context *ctx, unsigned act) {
  if (act & PRO_ACT_VIEW) pro_fb_toggle_view();
  if ((act & PRO_ACT_REDRAW) && ctx->device_connected) m8_reset_display();
  if (act & PRO_ACT_QUIT) {
    SDL_Log("Menu+Start: leaving m8c");
    ctx->app_state = QUIT;
  }
}

// Re-read the true state, in case events were lost (another program grabbed the pad, sleep...).
static bool sync_state(bool with_ranges) {
  unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
  if (ioctl(fd, EVIOCGKEY(sizeof(keys)), keys) < 0) return false;
  for (int code = 304; code <= 318; code++) {
    const int b = pro_map_code_to_button(code);
    if (b >= 0) map.down[b] = has_bit(keys, code);
  }
  struct input_absinfo a;
  if (ioctl(fd, EVIOCGABS(ABS_HAT0X), &a) == 0) map.hat_x = a.value;
  if (ioctl(fd, EVIOCGABS(ABS_HAT0Y), &a) == 0) map.hat_y = a.value;
  for (int s = 0; s < PS_COUNT; s++)
    for (int i = 0; i < 2; i++)
      if (ioctl(fd, EVIOCGABS(STICK_AXES[s][i]), &a) == 0) {
        if (with_ranges) {
          map.axis[s][i].min = a.minimum;
          map.axis[s][i].max = a.maximum;
          SDL_Log("Stick %d axis %d: %d..%d now %d", s, i, a.minimum, a.maximum, a.value);
        }
        map.axis[s][i].value = a.value;
      }
  for (int s = 0; s < PS_COUNT; s++) pro_map_axis(&map, s, 0, map.axis[s][0].value);
  return true;
}

static void open_pad(void) {
  char best[300] = "", best_name[128] = "";
  int best_score = 0;
  DIR *dir = opendir("/dev/input");
  if (!dir) return;
  struct dirent *e;
  while ((e = readdir(dir)) != NULL) {
    if (strncmp(e->d_name, "event", 5) != 0) continue;
    char path[300], name[128] = "";
    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
    SDL_snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
    const int f = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) continue;
    ioctl(f, EVIOCGNAME(sizeof(name) - 1), name);
    ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
    close(f);
    int score = 0;
    if (has_bit(keys, BTN_SOUTH) && has_bit(keys, BTN_START))
      score = SDL_strcasestr(name, "Brick Pro") ? 3 : SDL_strcasestr(name, "TRIMUI") ? 2 : 1;
    if (score > best_score) {
      best_score = score;
      SDL_strlcpy(best, path, sizeof(best));
      SDL_strlcpy(best_name, name, sizeof(best_name));
    }
  }
  closedir(dir);
  if (!best_score) return;
  fd = open(best, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return;
  SDL_Log("Controls: %s (%s)", best_name, best);
  sync_state(true);
}

static void close_pad(void) {
  if (fd >= 0) close(fd);
  fd = -1;
  release_all();
}

static void send_keys(struct app_context *ctx) {
  if (!ctx->device_connected) {
    sent_known = false;
    return;
  }
  const uint64_t now = SDL_GetTicksNS();
  if (!sent_known) {
    sent = 0;
    sent_known = m8_send_msg_controller(0) == 1;
    if (!sent_known) return;
  }
  const uint8_t want = pro_map_keys(&map);
  if (want == sent || now < stage_until_ns) return;
  const uint8_t next = pro_map_stage(sent, want);
  if (m8_send_msg_controller(next) == 1) {
    sent = next;
    if (next != want) stage_until_ns = now + STAGE_NS;
  } else {
    sent_known = false;
  }
}

static void read_pad(struct app_context *ctx) {
  struct input_event ev[32];
  ssize_t n;
  while ((n = read(fd, ev, sizeof(ev))) > 0) {
    for (size_t i = 0; i < (size_t)n / sizeof(ev[0]); i++) {
      if (ev[i].type == EV_SYN && ev[i].code == SYN_DROPPED) {
        dropped = true;
      } else if (ev[i].type == EV_SYN && ev[i].code == SYN_REPORT) {
        if (dropped) {
          dropped = false;
          sync_state(false);
        }
        send_keys(ctx);
      } else if (dropped) {
        continue;
      } else if (ev[i].type == EV_KEY && ev[i].value != 2) {
        apply_actions(ctx, pro_map_button(&map, pro_map_code_to_button(ev[i].code), ev[i].value != 0));
      } else if (ev[i].type == EV_ABS) {
        if (ev[i].code == ABS_HAT0X) map.hat_x = ev[i].value;
        else if (ev[i].code == ABS_HAT0Y) map.hat_y = ev[i].value;
        else
          for (int s = 0; s < PS_COUNT; s++)
            for (int a = 0; a < 2; a++)
              if (ev[i].code == STICK_AXES[s][a]) pro_map_axis(&map, s, a, ev[i].value);
      }
    }
  }
  if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
    SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "Controls disappeared, waiting for them to return");
    close_pad();
  }
}

void pro_input_init(void) {
  pro_map_init(&map, lookup);
  open_pad();
  if (fd < 0) SDL_LogError(SDL_LOG_CATEGORY_INPUT, "No controller found yet");
}

void pro_input_wait(struct app_context *ctx, uint64_t deadline) {
  for (;;) {
    uint64_t now = SDL_GetTicksNS();
    if (fd < 0 && now >= next_scan_ns) {
      next_scan_ns = now + SDL_NS_PER_SECOND;
      open_pad();
    }
    if (fd >= 0 && now >= next_sync_ns) {
      next_sync_ns = now + SDL_NS_PER_SECOND;
      read_pad(ctx); // drain first so the snapshot is never older than queued events
      if (fd >= 0) sync_state(false);
    }
    send_keys(ctx);
    if (pro_map_panic_quit(&map, now / SDL_NS_PER_MS)) ctx->app_state = QUIT;
    now = SDL_GetTicksNS();
    if (now >= deadline || ctx->app_state == QUIT) return;
    uint64_t until = deadline;
    if (stage_until_ns > now && stage_until_ns < until) until = stage_until_ns;
    const uint64_t left = until - now;
    struct timespec ts = {(time_t)(left / SDL_NS_PER_SECOND), (long)(left % SDL_NS_PER_SECOND)};
    struct pollfd p = {fd, POLLIN, 0};
    if (ppoll(&p, fd >= 0 ? 1 : 0, &ts, NULL) > 0) read_pad(ctx);
  }
}

void pro_input_close(void) { close_pad(); }
