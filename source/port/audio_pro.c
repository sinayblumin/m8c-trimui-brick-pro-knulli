// M8 USB audio -> Brick Pro output, with clock-drift correction.
// Pump-thread approach based on myldy20/m8c-trimui-brick-knulli (MIT).
#ifndef USE_LIBUSB
#include "audio.h"
#include "../pro_rate.h"
#include <SDL3/SDL.h>

#define FRAME 4 // S16 stereo
static const SDL_AudioSpec M8_SPEC = {SDL_AUDIO_S16LE, 2, 44100};
static SDL_AudioStream *in, *out;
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
  int kicks = 0, drops = 0, recent = 0;
  Uint64 silent_since = SDL_GetTicks(), last = SDL_GetTicksNS(), report = silent_since, window = silent_since;
  SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
  pro_rate_init(&rate, target);

  while (SDL_GetAtomicInt(&running)) {
    if (SDL_GetAtomicInt(&paused)) {
      started = false;
      silent_since = SDL_GetTicks();
      SDL_Delay(5);
      continue;
    }
    const Uint64 now = SDL_GetTicks();
    if (SDL_GetAudioStreamAvailable(in) <= 0) {
      if (now - silent_since > 1500) {
        if (!started && kicks < 3) {
          kicks++;
          SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "No sound from the M8 yet, restarting audio (%d/3)", kicks);
          SDL_PauseAudioStreamDevice(in);
          SDL_ClearAudioStream(in);
          SDL_Delay(20);
          SDL_ResumeAudioStreamDevice(in);
        }
        silent_since = now;
      }
      SDL_Delay(1);
      continue;
    }
    silent_since = now;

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

    int got;
    while ((got = SDL_GetAudioStreamData(in, buf, sizeof(buf))) > 0)
      SDL_PutAudioStreamData(out, buf, got);

    const Uint64 ns = SDL_GetTicksNS();
    queued = SDL_GetAudioStreamQueued(out) / FRAME;
    SDL_SetAudioStreamFrequencyRatio(
        out, (float)pro_rate_update(&rate, queued, (double)(ns - last) / 1e9));
    last = ns;
    if (now - report > 30000) {
      report = now;
      SDL_Log("Audio: queue %.1f ms, speed %+.0f ppm, dropouts %d", rate.avg / 44.1,
              (rate.ratio - 1.0) * 1e6, drops);
    }
    SDL_Delay(1);
  }
  return 0;
}

static void teardown(void) {
  if (in) SDL_DestroyAudioStream(in);
  if (out) SDL_DestroyAudioStream(out);
  in = out = NULL;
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

  SDL_AudioDeviceID m8 = 0, speaker = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
  int n = 0;
  SDL_AudioDeviceID *list = SDL_GetAudioRecordingDevices(&n);
  for (int i = 0; list && i < n; i++) {
    const char *name = SDL_GetAudioDeviceName(list[i]);
    SDL_Log("Recording device: %s", name ? name : "?");
    if (name && SDL_strstr(name, "M8")) m8 = list[i];
  }
  SDL_free(list);
  list = SDL_GetAudioPlaybackDevices(&n);
  for (int i = 0; list && i < n; i++) {
    const char *name = SDL_GetAudioDeviceName(list[i]);
    SDL_Log("Playback device: %s", name ? name : "?");
    if (name && wanted && SDL_strcasecmp(wanted, "Default") && SDL_strcasestr(name, wanted)) speaker = list[i];
  }
  SDL_free(list);
  if (!m8) {
    SDL_LogError(SDL_LOG_CATEGORY_AUDIO, "M8 sound device not found");
    teardown();
    return 0;
  }

  char frames[16];
  SDL_snprintf(frames, sizeof(frames), "%d", buffer_frames);
  SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, frames);
  // Both streams stay in the M8's own format; SDL converts once, on the way out.
  out = SDL_OpenAudioDeviceStream(speaker, &M8_SPEC, NULL, NULL);
  in = out ? SDL_OpenAudioDeviceStream(m8, &M8_SPEC, NULL, NULL) : NULL;
  if (!in) {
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
  SDL_ResumeAudioStreamDevice(in);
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
    SDL_PauseAudioStreamDevice(in);
    SDL_PauseAudioStreamDevice(out);
  } else {
    SDL_ClearAudioStream(in);
    SDL_ResumeAudioStreamDevice(in);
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
#endif
