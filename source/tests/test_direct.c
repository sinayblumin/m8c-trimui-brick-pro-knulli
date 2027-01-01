// Runs the patched direct-USB code against a pretend M8. Build with -DUSE_LIBUSB and src/backends/{m8_libusb,queue,slip}.c
#include <SDL3/SDL.h>
#include <assert.h>
#include <libusb.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "backends/m8.h"
#include "common.h"
// ---- the few SDL functions the code uses
static void vlog(const char *f, va_list a) { if (getenv("V")) { vprintf(f, a); puts(""); } }
#define L(...) va_list a; va_start(a, f); vlog(f, a); va_end(a)
void SDL_Log(const char *f, ...) { L(); }
void SDL_LogError(int c, const char *f, ...) { L(); }
void SDL_LogDebug(int c, const char *f, ...) {}
void SDL_LogCritical(int c, const char *f, ...) { L(); }
void SDL_LogWarn(int c, const char *f, ...) { L(); }
void SDL_Delay(Uint32 ms) { usleep(ms * 1000); }
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority p) { return true; }
struct SDL_Thread { pthread_t t; SDL_ThreadFunction f; void *d; };
static void *tr(void *p) { SDL_Thread *t = p; t->f(t->d); return NULL; }
SDL_Thread *SDL_CreateThreadRuntime(SDL_ThreadFunction f, const char *n, void *d, SDL_FunctionPointer b, SDL_FunctionPointer e) { SDL_Thread *t = malloc(sizeof *t); t->f = f; t->d = d; pthread_create(&t->t, NULL, tr, t); return t; }
void SDL_WaitThread(SDL_Thread *t, int *s) { pthread_join(t->t, NULL); free(t); }
SDL_Mutex *SDL_CreateMutex(void) { pthread_mutex_t *m = malloc(sizeof *m); pthread_mutex_init(m, NULL); return (SDL_Mutex *)m; }
void SDL_DestroyMutex(SDL_Mutex *m) { free(m); }
void SDL_LockMutex(SDL_Mutex *m) { pthread_mutex_lock((pthread_mutex_t *)m); }
void SDL_UnlockMutex(SDL_Mutex *m) { pthread_mutex_unlock((pthread_mutex_t *)m); }
SDL_Condition *SDL_CreateCondition(void) { pthread_cond_t *c = malloc(sizeof *c); pthread_cond_init(c, NULL); return (SDL_Condition *)c; }
void SDL_DestroyCondition(SDL_Condition *c) { free(c); }
void SDL_SignalCondition(SDL_Condition *c) { pthread_cond_signal((pthread_cond_t *)c); }
void SDL_WaitCondition(SDL_Condition *c, SDL_Mutex *m) { pthread_cond_wait((pthread_cond_t *)c, (pthread_mutex_t *)m); }
void *SDL_malloc(size_t n) { return malloc(n); }
void SDL_free(void *p) { free(p); }
char *SDL_strdup(const char *s) { return strdup(s); }
int SDL_atoi(const char *s) { return atoi(s); }
char *SDL_strtok_r(char *s, const char *d, char **p) { return strtok_r(s, d, p); }
#undef SDL_memcpy
void *SDL_memcpy(void *d, const void *s, size_t n) { return memmove(d, s, n); }
// ---- pretend libusb
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static volatile int plugged, inits, opens, claims, claim_fails; static char sent[256]; static int nsent, wake;
static struct libusb_transfer *rd, *done[16]; static int ndone; static int commands, last_len;
#define LK pthread_mutex_lock(&mu)
#define UL pthread_mutex_unlock(&mu)
static void fin(struct libusb_transfer *t, int st, int n) { t->status = st; t->actual_length = n; done[ndone++] = t; pthread_cond_broadcast(&cv); }
int libusb_init(libusb_context **c) { inits++; *c = (void *)1; return 0; }
void libusb_exit(libusb_context *c) { inits--; }
const char *libusb_error_name(int e) { return "err"; }
libusb_device_handle *libusb_open_device_with_vid_pid(libusb_context *c, uint16_t v, uint16_t p) { if (!plugged || p != 0x048a) return NULL; opens++; return (void *)2; }
void libusb_close(libusb_device_handle *h) { LK; assert(!rd); opens--; wake = 1; pthread_cond_broadcast(&cv); UL; }
int libusb_kernel_driver_active(libusb_device_handle *h, int i) { return 0; }
int libusb_detach_kernel_driver(libusb_device_handle *h, int i) { return 0; }
int libusb_claim_interface(libusb_device_handle *h, int i) { if (claim_fails) return -6; claims |= 1 << i; return 0; }
int libusb_release_interface(libusb_device_handle *h, int i) { claims &= ~(1 << i); return 0; }
int libusb_control_transfer(libusb_device_handle *h, uint8_t t, uint8_t r, uint16_t v, uint16_t i, unsigned char *d, uint16_t n, unsigned o) { return n; }
struct libusb_transfer *libusb_alloc_transfer(int n) { return calloc(1, sizeof(struct libusb_transfer) + 64); }
void libusb_free_transfer(struct libusb_transfer *t) { free(t); }
void libusb_transfer_set_stream_id(struct libusb_transfer *t, uint32_t i) {}
int libusb_submit_transfer(struct libusb_transfer *t) { LK; if (!plugged) { UL; return -4; }
  if (t->endpoint & 0x80) { assert(t->endpoint == 0x83 && t->timeout == 0); rd = t; } else { assert(t->endpoint == 0x03); memcpy(sent + nsent, t->buffer, t->length); nsent += t->length; fin(t, 0, t->length); } UL; return 0; }
int libusb_cancel_transfer(struct libusb_transfer *t) { LK; if (rd) { rd = NULL; fin(t, LIBUSB_TRANSFER_CANCELLED, 0); } UL; return 0; }
int libusb_handle_events(libusb_context *c) { LK; while (!ndone && !wake) pthread_cond_wait(&cv, &mu); wake = 0; struct libusb_transfer *q[16]; int n = ndone; memcpy(q, done, sizeof q); ndone = 0; UL;
  for (int i = 0; i < n; i++) q[i]->callback(q[i]); LK; pthread_cond_broadcast(&cv); UL; return 0; }
void libusb_lock_event_waiters(libusb_context *c) {} void libusb_unlock_event_waiters(libusb_context *c) {}
int libusb_event_handler_active(libusb_context *c) { return 1; }
int libusb_wait_for_event(libusb_context *c, struct timeval *t) { usleep(200); return 0; }
int libusb_set_option(libusb_context *c, enum libusb_option o, ...) { return 0; }
int libusb_wrap_sys_device(libusb_context *c, intptr_t f, libusb_device_handle **h) { return -1; }
ssize_t libusb_get_device_list(libusb_context *c, libusb_device ***l) { return 0; } void libusb_free_device_list(libusb_device **l, int u) {}
int libusb_get_device_descriptor(libusb_device *d, struct libusb_device_descriptor *e) { return -1; }
uint8_t libusb_get_port_number(libusb_device *d) { return 0; } uint8_t libusb_get_bus_number(libusb_device *d) { return 0; }
int libusb_open(libusb_device *d, libusb_device_handle **h) { return -1; }
// ---- test
int process_command(const uint8_t *d, uint32_t n) { commands++; last_len = n; return 1; }
static void feed(const uint8_t *b, int n) { LK; while (!rd) { UL; usleep(100); LK; } struct libusb_transfer *t = rd; rd = NULL; memcpy(t->buffer, b, n); fin(t, 0, n); UL; }
static void unplug(void) { LK; plugged = 0; if (rd) { struct libusb_transfer *t = rd; rd = NULL; fin(t, LIBUSB_TRANSFER_NO_DEVICE, 0); } UL; }
static int ok(const char *n, int c) { printf("%s %s\n", c ? "ok  " : "FAIL", n); if (!c) exit(1); return c; }
int main(void) {
  config_params_s conf; memset(&conf, 0, sizeof conf);
  alarm(30);
  for (int i = 0; i < 100; i++) assert(!m8_initialize(0, NULL));
  ok("waiting for the M8 does not pile up USB sessions", inits == 1);
  plugged = claim_fails = 1; ok("busy M8 is refused cleanly", !m8_initialize(0, NULL) && opens == 0 && inits == 0); claim_fails = 0;
  for (int round = 0; round < 50; round++) {
    plugged = 1; nsent = 0; commands = 0;
    if (!m8_initialize(0, NULL) || !m8_enable_display(1)) ok("connect", 0);
    if (memcmp(sent, "ER", 2)) ok("display switched on", 0);
    const uint8_t a[] = {0xFB, 1, 2}, b[] = {3, 0xC0}; feed(a, 3); feed(b, 2); // one command split over two packets
    for (int i = 0; i < 1000 && !commands; i++) { usleep(500); m8_process_data(&conf); }
    if (commands != 1 || last_len != 4) ok("screen command received", 0);
    nsent = 0; m8_send_msg_controller(0x40); if (nsent != 2 || sent[0] != 'C' || sent[1] != 0x40) ok("button sent", 0);
    if (round & 1) { nsent = 0; m8_close(); if (sent[0] != 'D') ok("goodbye sent", 0); }
    else { unplug(); int r = -99; for (int i = 0; i < 1000 && r != DEVICE_DISCONNECTED; i++) { usleep(500); r = m8_process_data(&conf); } if (r != DEVICE_DISCONNECTED) ok("unplug noticed", 0); }
    if (opens || claims || inits) { printf("round %d opens %d claims %d inits %d\n", round, opens, claims, inits); } if (opens || claims || inits) ok("everything released", 0);
  }
  ok("50 rounds of connect, draw, buttons, unplug or quit, reconnect", 1);
  return 0;
}
