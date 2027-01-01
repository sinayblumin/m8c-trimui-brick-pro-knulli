// M8 USB audio -> Brick Pro output, with clock-drift correction.
// Pump-thread approach based on myldy20/m8c-trimui-brick-knulli (MIT).
// Used by both programs: the kernel's own USB sound driver works even when the serial one is missing.
#include "audio.h"
#include "../pro_capture.h"
#include "../pro_rate.h"
#include <SDL3/SDL.h>
#include <pthread.h>

#define FRAME 4 // S16 stereo
static const SDL_AudioSpec M8_SPEC = {SDL_AUDIO_S16LE, 2, 44100};
static SDL_AudioStream *out;
static SDL_Thread *thread;
static SDL_AtomicInt running, paused;
static bool ready;
static int buffer_frames;

static void put_silence(int frames) {
  static const Uint8 zero[4096];
  for (int left = frames * FRAME; left > 0;) {
    const int n = SDL_min(left, (int)sizeof(zero));
    if (!SDL_PutAudioStreamData(out, zero, n)) return;
    left -= n;
  }
}

static int SDLCALL pump(void *unused) {
  (void)unused;
  Uint8 buf[8192];
  pro_rate rate;
  int base = buffer_frames * 3 / 2 + 256, target = base;
  bool started = false;
  int drops = 0, recent = 0;
  int peak = 0; // loudest sample since the last report, tells "no sound sent" from "sound not played"
  Uint64 last = SDL_GetTicksNS(), window = SDL_GetTicks(), report = window > 25000 ? window - 25000 : 0;
  // Ahead of everything ordinary on the Brick. This loop sleeps 1 ms every time round, so it cannot hog a core.
  const struct sched_param urgent = {.sched_priority = 5};
  if (pthread_setschedparam(pthread_self(), SCHED_RR, &urgent) != 0) SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
  pro_rate_init(&rate, target);

  while (SDL_GetAtomicInt(&running)) {
    const Uint64 now = SDL_GetTicks();
    int got = pro_capture_read(buf, sizeof(buf) / FRAME);
    if (SDL_GetAtomicInt(&paused)) { // keep reading, so the M8's buffer never fills up, but throw it away
      started = false;
      SDL_Delay(5);
      continue;
    }
    if (got <= 0) {
      SDL_Delay(1);
      continue;
    }

    int queued = SDL_GetAudioStreamQueued(out) / FRAME;
    if (!started) {
      SDL_ClearAudioStream(out);
      pro_rate_init(&rate, target);
      put_silence(target);
      started = true;
      last = SDL_GetTicksNS();
      SDL_Log("M8 audio running, buffer %d, queue target %d frames", buffer_frames, target);
    } else if (queued == 0) {
      // Ran dry. Refill, and if it keeps happening settle on a deeper queue.
      drops++;
      if (now - window > 10000) { window = now; recent = 0; }
      if (++recent >= 3 && target < base + buffer_frames * 3) {
        target += buffer_frames / 2;
        recent = 0;
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "Sound ran dry repeatedly, queue target now %d frames", target);
      }
      pro_rate_init(&rate, target);
      put_silence(target / 2);
    } else if (queued > target + buffer_frames * 4) {
      // A stall left a backlog: skip it rather than play late for ever.
      SDL_ClearAudioStream(out);
      pro_rate_init(&rate, target);
      put_silence(target / 2);
    }

    for (; got > 0; got = pro_capture_read(buf, sizeof(buf) / FRAME)) {
      for (int i = 0; i + 1 < got * FRAME; i += 2) {
        const int v = (Sint16)(buf[i] | buf[i + 1] << 8);
        peak = SDL_max(peak, SDL_abs(v));
      }
      SDL_PutAudioStreamData(out, buf, got * FRAME);
    }

    const Uint64 ns = SDL_GetTicksNS();
    queued = SDL_GetAudioStreamQueued(out) / FRAME;
    SDL_SetAudioStreamFrequencyRatio(
        out, (float)pro_rate_update(&rate, queued, (double)(ns - last) / 1e9));
    last = ns;
    if (now - report > 30000) {
      report = now;
      SDL_Log("Audio: queue %.1f ms, speed %+.0f ppm, dropouts %d, overruns %d, restarts %d, loudest %d",
              rate.avg / 44.1, (rate.ratio - 1.0) * 1e6, drops, pro_capture_overruns, pro_capture_restarts, peak);
      peak = 0;
    }
    SDL_Delay(1);
  }
  return 0;
}

static void teardown(void) {
  pro_capture_close();
  if (out) SDL_DestroyAudioStream(out);
  out = NULL;
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

int audio_initialize(const char *wanted, unsigned int configured_frames) {
  if (ready) return 1;
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "Audio init failed: %s", SDL_GetError());
    return 0;
  }
  const char *env = SDL_getenv("AUDIO_BUFFER");
  buffer_frames = env ? SDL_atoi(env) : (int)configured_frames;
  if (buffer_frames < 128 || buffer_frames > 4096) buffer_frames = 512;

  SDL_AudioDeviceID speaker = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
  int n = 0;
  SDL_AudioDeviceID *list = SDL_GetAudioPlaybackDevices(&n);
  for (int i = 0; list && i < n; i++) {
    const char *name = SDL_GetAudioDeviceName(list[i]);
    SDL_Log("Playback device: %s", name ? name : "?");
    if (name && wanted && SDL_strcasecmp(wanted, "Default") && SDL_strcasestr(name, wanted)) speaker = list[i];
  }
  SDL_free(list);
  if (!pro_capture_open()) {
    teardown();
    return 0;
  }

  char frames[16];
  SDL_snprintf(frames, sizeof(frames), "%d", buffer_frames);
  SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, frames);
  // Everything stays in the M8's own format; SDL converts once, on the way out.
  out = SDL_OpenAudioDeviceStream(speaker, &M8_SPEC, NULL, NULL);
  if (!out) {
    SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "Cannot open audio: %s", SDL_GetError());
    teardown();
    return 0;
  }
  SDL_SetAtomicInt(&paused, 0);
  SDL_SetAtomicInt(&running, 1);
  thread = SDL_CreateThread(pump, "m8-audio", NULL);
  if (!thread) {
    teardown();
    return 0;
  }
  SDL_ResumeAudioStreamDevice(out);
  ready = true;
  return 1;
}

void audio_toggle(const char *device, unsigned int frames) {
  if (!ready) {
    audio_initialize(device, frames);
    return;
  }
  const int pause = !SDL_GetAtomicInt(&paused);
  SDL_SetAtomicInt(&paused, pause);
  if (pause) {
    SDL_PauseAudioStreamDevice(out);
  } else {
    SDL_ResumeAudioStreamDevice(out);
  }
}

void audio_close(void) {
  if (!ready) return;
  SDL_SetAtomicInt(&running, 0);
  SDL_WaitThread(thread, NULL);
  thread = NULL;
  teardown();
  ready = false;
}
