#!/usr/bin/env python3
"""Apply the TrimUI Brick Pro changes to a clean m8c v2.2.3 checkout."""
import pathlib, shutil, sys
root, here = pathlib.Path(sys.argv[1]), pathlib.Path(__file__).resolve().parent
src = root / "src"
def sub(name, old, new):
    p = src / name; t = p.read_text()
    if t.count(old) != 1: raise SystemExit(f"{name}: expected one match for {old[:60]!r}, found {t.count(old)}")
    p.write_text(t.replace(old, new))

for f in here.glob("pro_*.[ch]"): shutil.copy(f, src)
shutil.copy(here / "audio_pro.c", src / "backends" / "audio_sdl.c")

# --- screen: render into memory, then copy to the framebuffer
sub("render.c", '#include "render.h"\n', '#include "render.h"\n#include "pro_fb.h"\n')
sub("render.c", "static SDL_Renderer *rend;\n", "static SDL_Renderer *rend;\nstatic SDL_Surface *pro_surface;\n")
sub("render.c", """  if (!SDL_CreateWindowAndRenderer("M8C", texture_width * 2, texture_height * 2,
                                   SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                       SDL_WINDOW_OPENGL | conf->init_fullscreen,
                                   &win, &rend)) {
    SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "Couldn't create window and renderer: %s",
                    SDL_GetError());
    return false;
  }

  SDL_SetRenderVSync(rend, 1);
""", """  conf->integer_scaling = 1; // scaling happens in pro_fb.c
  if (!pro_fb_init("/dev/fb0")) return 0;
  pro_surface = SDL_CreateSurface(texture_width, texture_height, SDL_PIXELFORMAT_ARGB8888);
  rend = pro_surface ? SDL_CreateSoftwareRenderer(pro_surface) : NULL;
  if (rend == NULL) {
    SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "Couldn't create renderer: %s", SDL_GetError());
    return 0;
  }
""")
sub("render.c", """    SDL_LogCritical(SDL_LOG_CATEGORY_RENDER, "Couldn't present renderer: %s", SDL_GetError());
  }
""", """    SDL_LogCritical(SDL_LOG_CATEGORY_RENDER, "Couldn't present renderer: %s", SDL_GetError());
  }
  pro_fb_present(pro_surface, global_background_color);
""")
sub("render.c", "  SDL_DestroyRenderer(rend);\n  SDL_DestroyWindow(win);\n",
    "  SDL_DestroyRenderer(rend);\n  rend = NULL;\n  pro_fb_close();\n  SDL_DestroySurface(pro_surface);\n  pro_surface = NULL;\n")

# --- controls: our own reader paces the main loop, so presses never wait for a frame
sub("main.c", '#include "gamepads.h"\n', '#include "pro_input.h"\n')
sub("main.c", 'SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "120");', 'SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "0"); // paced by pro_input_wait')
sub("main.c", """  if (gamepads_initialize() < 0) {
    SDL_LogCritical(SDL_LOG_CATEGORY_ERROR, "Failed to initialize game controllers.");
    return SDL_APP_FAILURE;
  }
""", "  pro_input_init();\n")
sub("main.c", "    gamepads_close();\n", "    pro_input_close();\n")
sub("main.c", """  struct app_context *ctx = appstate;
  SDL_AppResult app_result = SDL_APP_CONTINUE;
""", """  struct app_context *ctx = appstate;
  SDL_AppResult app_result = SDL_APP_CONTINUE;

  static Uint64 next_frame = 0;
  const Uint64 now = SDL_GetTicksNS();
  next_frame += SDL_NS_PER_SECOND / 120;
  if (next_frame < now) next_frame = now; // fell behind: do not try to catch up
  pro_input_wait(ctx, next_frame);
""")
sub("events.c", '#include "gamepads.h"\n', "")
sub("events.c", """    // Reinitialize game controllers on controller add/remove/remap
    gamepads_initialize();
""", "")
# --- sound: the M8's audio can appear after its serial port, so keep trying for a while
sub("main.c", "          ctx->conf.audio_enabled = 0;\n", "")
sub("main.c", """    const int result = m8_process_data(&ctx->conf);
""", """    static Uint64 audio_retry = 0;
    static int audio_tries = 0;
    if (ctx->conf.audio_enabled && audio_tries < 10 && now > audio_retry) {
      audio_retry = now + 2 * SDL_NS_PER_SECOND;
      audio_tries = audio_initialize(ctx->conf.audio_device_name, ctx->conf.audio_buffer_size)
                        ? 10 : audio_tries + 1;
    }
    const int result = m8_process_data(&ctx->conf);
    if (result == DEVICE_DISCONNECTED) audio_tries = 0;
""")
# m8c's direct-USB sound takes the M8's sound card away from the system and cannot be started twice or
# stopped safely. Leave it out: audio_pro.c serves both programs.
sub("backends/audio_libusb.c", "#ifdef USE_LIBUSB\n", "#ifdef USE_LIBUSB_AUDIO\n")
# --- leaving: whatever a driver does, never keep the user stuck in here
sub("main.c", "#include <stdlib.h>\n", "#include <stdlib.h>\n#include <unistd.h>\n")
sub("main.c", "  (void)result; // Suppress compiler warning\n", "  (void)result; // Suppress compiler warning\n  alarm(4); // still closing after 4 s: the system ends the program\n")
sub("config.c", "c.audio_enabled = 0;", "c.audio_enabled = 1;")
sub("config.c", "c.wait_packets = 256;", "c.wait_packets = 1024;")
# --- direct USB: talks to the M8 without a kernel serial driver (built with USE_LIBUSB).
# Idea and first working Brick build: wardgco, Aalenberg/m8c-trimui-brick-pro-nextui issue 1.
U = "backends/m8_libusb.c"
sub(U, "static int do_exit = 0;\nstatic int async_transfer_active = 0;",
    "static _Atomic int do_exit = 0;\nstatic _Atomic int device_lost = 0;\nstatic _Atomic int async_transfer_active = 0;")
sub(U, "static int shutdown_in_progress = 0;", "static _Atomic int shutdown_in_progress = 0;")
sub(U, """      SDL_Log("Audio loop error: %s\\n", libusb_error_name(rc));
      break;
""", """      SDL_Log("USB loop error: %s", libusb_error_name(rc));
      SDL_Delay(10); // keep serving events: writes wait for them
""")
sub(U, """    SDL_LogError(SDL_LOG_CATEGORY_SYSTEM, "Async transfer failed with status: %s", 
                 libusb_error_name(xfr->status));
    if (!shutdown_in_progress && libusb_submit_transfer(xfr) < 0) {
      SDL_LogError(SDL_LOG_CATEGORY_SYSTEM, "Error re-submitting failed transfer");
      async_transfer_active = 0;
    }
    return;
""", """    SDL_LogError(SDL_LOG_CATEGORY_SYSTEM, "M8 connection lost (transfer status %d)", xfr->status);
    device_lost = 1;
    async_transfer_active = 0;
    return;
""")
sub(U, """                   libusb_error_name(submit_result));
      async_transfer_active = 0;
""", """                   libusb_error_name(submit_result));
      device_lost = 1;
      async_transfer_active = 0;
""")
sub(U, "  int *completed = transfer->user_data;", "  _Atomic int *completed = transfer->user_data;")
sub(U, "  int completed = 0;\n", "  _Atomic int completed = 0;\n")
sub(U, "&async_callback, slip, 300);", "&async_callback, slip, 0);")
sub(U, "    for (int i = 0; i < 10 && async_transfer_active; i++) {", "    for (int i = 0; i < 500 && async_transfer_active; i++) {")
sub(U, "  (void)conf; // Suppress unused parameter warning\n", """  (void)conf; // Suppress unused parameter warning
  if (device_lost) {
    m8_close();
    return DEVICE_DISCONNECTED;
  }
""")
t = (src / U).read_text()
a, b = t.index("int m8_close() {"), t.index("int m8_send_msg_controller")
t = t[:a] + """static void release_device(void) {
  if (devh == NULL) return;
  async_read_stop();
  for (int if_num = 0; if_num < 2; if_num++) libusb_release_interface(devh, if_num);
  do_exit = 1;
  libusb_close(devh); // also wakes the event thread
  devh = NULL;
  if (usb_thread) {
    SDL_WaitThread(usb_thread, NULL);
    usb_thread = NULL;
    destroy_queue(&queue);
  }
  if (async_transfer) {
    libusb_free_transfer(async_transfer);
    async_transfer = NULL;
  }
  libusb_exit(ctx);
  ctx = NULL;
  do_exit = device_lost = async_transfer_active = shutdown_in_progress = 0;
}

int m8_close() {
  if (devh == NULL) return 1;
  SDL_Log("Disconnecting M8");
  if (!device_lost) {
    char buf[1] = {'D'};
    if (blocking_write(buf, 1, 50) != 1) SDL_Log("M8 did not confirm the disconnect");
  }
  release_device();
  return 1;
}

""" + t[b:]
(src / U).write_text(t)
sub(U, "int init_interface() {\n", "static void release_device(void);\nint init_interface() {\n")
t = (src / U).read_text()
t = t.replace("""      libusb_close(devh);
      devh = NULL;
      return 0;
""", "      release_device();\n      return 0;\n")
old = """    SDL_Log("Error during control transfer: %s", libusb_error_name(rc));
    return 0;
"""
assert t.count(old) == 2
t = t.replace(old, old.replace("    return 0;", "    release_device();\n    return 0;")).replace("sizeof(encoding), 0);", "sizeof(encoding), 1000);").replace("ACM_CTRL_RTS, 0, NULL, 0, 0);", "ACM_CTRL_RTS, 0, NULL, 0, 1000);")
old = """  int r;
  r = libusb_init(&ctx);
  if (r < 0) {
    SDL_Log("libusb_init failed: %s", libusb_error_name(r));
    return 0;
  }
  if (preferred_device == NULL) {"""
assert t.count(old) == 1
t = t.replace(old, old.replace("r = libusb_init(&ctx);", "r = ctx ? 0 : libusb_init(&ctx); // called every second while waiting"))
(src / U).write_text(t)
print("patched")
