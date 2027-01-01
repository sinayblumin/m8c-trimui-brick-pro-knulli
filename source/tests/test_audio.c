// Runs the real sound code (port/audio_pro.c) against pretend sound devices: an M8 that sends a tone, and a speaker.
#include <SDL3/SDL.h>
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <sys/stat.h>
#include "pro_capture.h"
#include "backends/audio.h"
struct SDL_AudioStream { int rec, on, frames; double t; long loud; };
#define CAPACITY 7056
enum { PREPARED, RUNNING, XRUN, DEAD };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static int alive, inits; static _Atomic int busy, stall, pcms; static long played, loud, dry;
static Uint64 ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
Uint64 SDL_GetTicksNS(void) { return ns(); } Uint64 SDL_GetTicks(void) { return ns() / 1000000; }
void SDL_Delay(Uint32 ms) { usleep(ms * 1000); }
#define LOG(n) void n(int c, const char *f, ...) { if (getenv("V")) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); } }
LOG(SDL_LogError) LOG(SDL_LogWarn)
void SDL_Log(const char *f, ...) { if (getenv("V")) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); } }
bool SDL_InitSubSystem(SDL_InitFlags f) { inits++; return true; } void SDL_QuitSubSystem(SDL_InitFlags f) { inits--; }
const char *SDL_GetError(void) { return ""; } const char *SDL_getenv(const char *n) { return getenv(n); }
int SDL_atoi(const char *s) { return atoi(s); } int SDL_abs(int v) { return abs(v); }
char *SDL_strstr(const char *a, const char *b) { return strstr(a, b); } char *SDL_strcasestr(const char *a, const char *b) { return strcasestr(a, b); }
int SDL_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
int SDL_snprintf(char *b, size_t n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, n, f, a); va_end(a); return r; }
void SDL_free(void *p) { free(p); } bool SDL_SetHint(const char *a, const char *b) { return true; }
int SDL_GetAtomicInt(SDL_AtomicInt *a) { return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST); }
int SDL_SetAtomicInt(SDL_AtomicInt *a, int v) { return __atomic_exchange_n(&a->value, v, __ATOMIC_SEQ_CST); }
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority p) { return true; }
struct SDL_Thread { pthread_t t; SDL_ThreadFunction f; };
static void *tr(void *p) { ((SDL_Thread *)p)->f(NULL); return NULL; }
SDL_Thread *SDL_CreateThreadRuntime(SDL_ThreadFunction f, const char *n, void *d, SDL_FunctionPointer b, SDL_FunctionPointer e) { SDL_Thread *t = malloc(sizeof *t); t->f = f; pthread_create(&t->t, NULL, tr, t); return t; }
void SDL_WaitThread(SDL_Thread *t, int *s) { pthread_join(t->t, NULL); free(t); }
static SDL_AudioDeviceID *ids(int n, int a, int *c) { SDL_AudioDeviceID *l = calloc(3, 4); l[0] = a; l[1] = a + 1; *c = n; return l; }
SDL_AudioDeviceID *SDL_GetAudioPlaybackDevices(int *c) { return ids(1, 20, c); }
const char *SDL_GetAudioDeviceName(SDL_AudioDeviceID i) { return "audiocodec:x"; }
SDL_AudioStream *SDL_OpenAudioDeviceStream(SDL_AudioDeviceID d, const SDL_AudioSpec *s, SDL_AudioStreamCallback c, void *u) {
  assert(d == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK); SDL_AudioStream *a = calloc(1, sizeof *a); alive++; return a; }
void SDL_DestroyAudioStream(SDL_AudioStream *s) { alive--; free(s); }
static void run(SDL_AudioStream *s) { double now = ns() / 1e9; if (s->on) { int n = (int)((now - s->t) * 44100); if (n > 0) { s->t += n / 44100.0;
  if (s->rec) s->frames += n; else { if (n > s->frames) { dry++; n = s->frames; } s->frames -= n; played += n; } } } else s->t = now; }
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *s) { pthread_mutex_lock(&mu); run(s); s->on = 1; pthread_mutex_unlock(&mu); return true; }
bool SDL_PauseAudioStreamDevice(SDL_AudioStream *s) { pthread_mutex_lock(&mu); run(s); s->on = 0; pthread_mutex_unlock(&mu); return true; }
bool SDL_ClearAudioStream(SDL_AudioStream *s) { pthread_mutex_lock(&mu); run(s); s->frames = 0; pthread_mutex_unlock(&mu); return true; }
static int left(SDL_AudioStream *s) { pthread_mutex_lock(&mu); run(s); int f = s->frames * 4; pthread_mutex_unlock(&mu); return f; }
int SDL_GetAudioStreamQueued(SDL_AudioStream *s) { return left(s); }
int SDL_strncmp(const char *a, const char *b, size_t n) { return strncmp(a, b, n); }
// A pretend ALSA sound card. Like the real one: full buffer = overrun, and after "prepare" nothing comes until "start".
typedef struct { int state, frames; double t; } fake; static fake *card;
static int f_open(void **p, const char *n, int dir, int mode) { assert(!strcmp(n, "hw:1,0") && dir == 1 && mode == 1); if (busy) return -16; pthread_mutex_lock(&mu); card = calloc(1, sizeof *card); pcms++; pthread_mutex_unlock(&mu); *p = card; return 0; }
static int f_params(void *p, int f, int a, unsigned c, unsigned r, int s, unsigned us) { assert(f == 2 && a == 3 && c == 2 && r == 44100 && us == 160000); return 0; }
static int f_prepare(void *p) { fake *k = p; pthread_mutex_lock(&mu); int r = k->state == DEAD ? -19 : 0; if (!r) { k->state = PREPARED; k->frames = 0; } pthread_mutex_unlock(&mu); return r; }
static int f_start(void *p) { fake *k = p; pthread_mutex_lock(&mu); k->state = RUNNING; k->t = ns() / 1e9; pthread_mutex_unlock(&mu); return 0; }
static long f_readi(void *p, void *b, unsigned long n) { fake *k = p; if (stall) { usleep(stall * 1000); stall = 0; } pthread_mutex_lock(&mu); long r; double now = ns() / 1e9;
  if (k->state == RUNNING) { int g = (int)((now - k->t) * 44100); k->t += g / 44100.0; k->frames += g; if (k->frames > CAPACITY) k->state = XRUN; }
  if (k->state == DEAD) r = -19; else if (k->state == XRUN) r = -32; else if (k->state == PREPARED || !k->frames) r = -EAGAIN;
  else { r = SDL_min((long)n, k->frames); k->frames -= r; for (long i = 0; i < r * 2; i++) ((Sint16 *)b)[i] = i & 2 ? 9000 : -9000; } pthread_mutex_unlock(&mu); return r; }
static int f_close(void *p) { pthread_mutex_lock(&mu); pcms--; card = NULL; free(p); pthread_mutex_unlock(&mu); return 0; }
static const char *f_err(int e) { return "fake error"; }
SDL_SharedObject *SDL_LoadObject(const char *n) { assert(!strcmp(n, "libasound.so.2")); return (void *)1; } void SDL_UnloadObject(SDL_SharedObject *o) {}
SDL_FunctionPointer SDL_LoadFunction(SDL_SharedObject *o, const char *n) {
#define F(s, f) if (!strcmp(n, s)) return (SDL_FunctionPointer)f;
  F("snd_pcm_open", f_open) F("snd_pcm_set_params", f_params) F("snd_pcm_prepare", f_prepare) F("snd_pcm_start", f_start) F("snd_pcm_readi", f_readi) F("snd_pcm_close", f_close) F("snd_strerror", f_err) return NULL; }
static void plug(int on) { mkdir(PRO_ASOUND, 0755); mkdir(PRO_ASOUND "/card0", 0755); mkdir(PRO_ASOUND "/card1", 0755); FILE *f = fopen(PRO_ASOUND "/card1/usbid", "w"); fputs(on ? "16c0:048a\n" : "1234:5678\n", f); fclose(f); }
static void poke(int state) { pthread_mutex_lock(&mu); if (card) card->state = state; pthread_mutex_unlock(&mu); }
static long heard(double secs) { pthread_mutex_lock(&mu); long a = loud; pthread_mutex_unlock(&mu); usleep(secs * 1e6); pthread_mutex_lock(&mu); a = loud - a; pthread_mutex_unlock(&mu); return a; }
bool SDL_PutAudioStreamData(SDL_AudioStream *s, const void *b, int n) { pthread_mutex_lock(&mu); run(s); s->frames += n / 4; if (((const Sint16 *)b)[0]) loud += n / 4; pthread_mutex_unlock(&mu); return true; }
bool SDL_SetAudioStreamFrequencyRatio(SDL_AudioStream *s, float r) { return r > 0.9f && r < 1.1f; }
static void ok(const char *n, int c) { printf("%s %s\n", c ? "ok  " : "FAIL", n); if (!c) exit(1); }
int main(void) {
  alarm(40); plug(0);
  ok("no M8 sound card yet: refused, nothing left open", !audio_initialize("Default", 512) && !alive && !inits && !pcms); plug(1);
  busy = 1; ok("sound card busy: refused, nothing left open", !audio_initialize("Default", 512) && !alive && !inits && !pcms); busy = 0;
  ok("starts when it appears", audio_initialize("Default", 512) == 1);
  ok("starting again changes nothing", audio_initialize("Default", 512) == 1 && alive == 1 && pcms == 1 && inits == 1);
  sleep(2); pthread_mutex_lock(&mu); long l = loud, p = played; pthread_mutex_unlock(&mu); ok("the M8's sound reaches the speaker", l > 70000 && p > 70000);
  stall = 100; ok("Brick busy for 100 ms: nothing lost", heard(1) > 40000 && pro_capture_overruns == 0);
  stall = 400; heard(0.6); ok("busy for 400 ms: overrun, sound comes back by itself", pro_capture_overruns == 1 && heard(1) > 40000 && pro_capture_restarts == 0);
  poke(PREPARED); heard(0.7); ok("silently stopped (the 1.1.2 bug): restarted", pro_capture_restarts == 1 && heard(1) > 40000);
  poke(DEAD); heard(0.3); ok("sound card error: reopened", pro_capture_restarts == 2 && heard(1) > 40000);
  busy = 1; poke(DEAD); ok("gone for a while: waits quietly", heard(1.5) < 5000 && !pcms); busy = 0; heard(1.2); ok("and comes back", heard(1) > 40000 && pcms == 1);
  audio_toggle("Default", 512); heard(0.3); ok("paused: silent", heard(0.5) == 0); audio_toggle("Default", 512); heard(0.1); ok("resumed", heard(1) > 40000);
  audio_close(); ok("closes completely", !alive && !inits && !pcms); audio_close();
  for (int i = 0; i < 30; i++) { if (!audio_initialize("Default", 512)) ok("reopen", 0); usleep(20000); audio_close(); if (alive || inits || pcms) ok("leak", 0); }
  ok("30 rounds of open and close", 1); return 0;
}
