#include "pro_capture.h"
#include <SDL3/SDL.h>
#include <errno.h>
#include <stdio.h>

#ifndef PRO_ASOUND
#define PRO_ASOUND "/proc/asound"
#endif
#define BUFFER_US 160000   // room for a 160 ms stall. Adds no delay: whatever is there is read at once
#define SILENT_MS 400      // the M8 sends all the time, also silence. Nothing for this long = stopped
#define RETRY_MS 1000

typedef struct _snd_pcm snd_pcm_t;
enum { CAPTURE = 1, NONBLOCK = 1, S16_LE = 2, RW_INTERLEAVED = 3 };
static int (*p_open)(snd_pcm_t **, const char *, int, int);
static int (*p_set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
static int (*p_prepare)(snd_pcm_t *);
static int (*p_start)(snd_pcm_t *);
static long (*p_readi)(snd_pcm_t *, void *, unsigned long);
static int (*p_close)(snd_pcm_t *);
static const char *(*p_strerror)(int);

int pro_capture_overruns, pro_capture_restarts;
static snd_pcm_t *pcm;
static Uint64 last_data, last_try;

static bool load(void) {
  static SDL_SharedObject *lib;
  if (lib) return true;
  SDL_SharedObject *l = SDL_LoadObject("libasound.so.2");
  if (!l) return false;
#define SYM(v, n) if (!(*(SDL_FunctionPointer *)&v = SDL_LoadFunction(l, n))) { SDL_UnloadObject(l); return false; }
  SYM(p_open, "snd_pcm_open") SYM(p_set_params, "snd_pcm_set_params") SYM(p_prepare, "snd_pcm_prepare")
  SYM(p_start, "snd_pcm_start") SYM(p_readi, "snd_pcm_readi") SYM(p_close, "snd_pcm_close")
  SYM(p_strerror, "snd_strerror")
  lib = l;
  return true;
}

static int find_card(void) {
  for (int i = 0; i < 32; i++) {
    char path[256], id[32] = "";
    SDL_snprintf(path, sizeof(path), PRO_ASOUND "/card%d/usbid", i);
    FILE *f = fopen(path, "r");
    if (!f) continue;
    if (!fgets(id, sizeof(id), f)) id[0] = 0;
    fclose(f);
    if (SDL_strncmp(id, "16c0:048a", 9) == 0 || SDL_strncmp(id, "16c0:048b", 9) == 0) return i;
  }
  return -1;
}

void pro_capture_close(void) {
  if (pcm) p_close(pcm);
  pcm = NULL;
}

static bool open_card(bool quiet) {
  last_try = SDL_GetTicks();
  if (!load()) {
    if (!quiet) SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "M8 sound: libasound.so.2 not usable");
    return false;
  }
  const int card = find_card();
  if (card < 0) {
    if (!quiet) SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "M8 sound card not found");
    return false;
  }
  char name[16];
  SDL_snprintf(name, sizeof(name), "hw:%d,0", card);
  int rc = p_open(&pcm, name, CAPTURE, NONBLOCK);
  if (rc < 0) pcm = NULL;
  else if ((rc = p_set_params(pcm, S16_LE, RW_INTERLEAVED, 2, 44100, 0, BUFFER_US)) >= 0) rc = p_start(pcm);
  if (rc < 0) {
    if (!quiet) SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "M8 sound: cannot open %s: %s", name, p_strerror(rc));
    pro_capture_close();
    return false;
  }
  last_data = SDL_GetTicks();
  return true;
}

bool pro_capture_open(void) {
  pro_capture_overruns = pro_capture_restarts = 0;
  return open_card(false);
}

int pro_capture_read(void *buf, int frames) {
  const Uint64 now = SDL_GetTicks();
  if (pcm) {
    const long n = p_readi(pcm, buf, (unsigned long)frames);
    if (n > 0) {
      last_data = now;
      return (int)n;
    }
    if (n == -EPIPE) { // we were late and the buffer filled up: start again from now
      pro_capture_overruns++;
      if (p_prepare(pcm) >= 0 && p_start(pcm) >= 0) return 0;
    } else if ((n == 0 || n == -EAGAIN || n == -EINTR) && now - last_data < SILENT_MS) {
      return 0;
    }
    SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "M8 sound stopped (%s), restarting it", n < 0 ? p_strerror((int)n) : "no data");
    pro_capture_close();
  } else if (now - last_try < RETRY_MS) {
    return 0;
  }
  if (open_card(true)) pro_capture_restarts++;
  return 0;
}
