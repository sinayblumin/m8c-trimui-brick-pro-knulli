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
sub("config.c", "c.audio_enabled = 0;", "c.audio_enabled = 1;")
sub("config.c", "c.wait_packets = 256;", "c.wait_packets = 1024;")
print("patched")
