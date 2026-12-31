// Copies finished m8c frames to the Linux framebuffer, touching only rows that changed.
// Framebuffer approach based on myldy20/m8c-trimui-brick-knulli (MIT).
#include "pro_fb.h"
#include "pro_scale.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int fd = -1;
static uint8_t *mem;
static size_t mem_size;
static struct fb_fix_screeninfo fix;
static struct fb_var_screeninfo var;
static pro_scaler *scaler;
static bool full_view;
static SDL_Surface *last;
static uint32_t last_border;
static uint64_t last_full;

bool pro_fb_init(const char *path) {
  const char *view = SDL_getenv("VIEW");
  full_view = view && SDL_strcasecmp(view, "full") == 0;
  fd = open(path, O_RDWR | O_CLOEXEC);
  if (fd < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0) {
    SDL_LogCritical(SDL_LOG_CATEGORY_VIDEO, "Cannot open screen %s: %s", path, strerror(errno));
    pro_fb_close();
    return false;
  }
  SDL_Log("Screen: %ux%u virtual %ux%u offset %u,%u, %u bpp, stride %u", var.xres, var.yres,
          var.xres_virtual, var.yres_virtual, var.xoffset, var.yoffset, var.bits_per_pixel, fix.line_length);
  if (var.bits_per_pixel != 32 || var.red.offset != 16 || var.green.offset != 8 || var.blue.offset != 0) {
    SDL_LogCritical(SDL_LOG_CATEGORY_VIDEO, "Unexpected screen pixel format");
    pro_fb_close();
    return false;
  }
  mem_size = fix.smem_len ? fix.smem_len : (size_t)fix.line_length * var.yres_virtual;
  mem = mmap(NULL, mem_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (mem == MAP_FAILED) {
    mem = NULL;
    SDL_LogCritical(SDL_LOG_CATEGORY_VIDEO, "Cannot map the screen: %s", strerror(errno));
    pro_fb_close();
    return false;
  }
  return true;
}

static void draw(void) {
  if (!mem || !last) return;
  struct fb_var_screeninfo now;
  if (ioctl(fd, FBIOGET_VSCREENINFO, &now) == 0) {
    if (now.xoffset != var.xoffset || now.yoffset != var.yoffset) pro_scaler_invalidate(scaler);
    var.xoffset = now.xoffset;
    var.yoffset = now.yoffset;
  }
  const size_t start = (size_t)var.yoffset * fix.line_length + (size_t)var.xoffset * 4;
  const size_t end = start + (size_t)(var.yres - 1) * fix.line_length + (size_t)var.xres * 4;
  if (end > mem_size) return;
  if (!scaler) {
    scaler = pro_scaler_create(last->w, last->h, (int)var.xres, (int)var.yres, full_view);
    if (!scaler) return;
    int x, y, w, h;
    pro_scaler_rect(scaler, &x, &y, &w, &h);
    SDL_Log("View: %s, %dx%d at %d,%d", full_view ? "full" : "crisp", w, h, x, y);
  }
  // Repair the whole picture now and then, in case something else drew on the screen.
  const uint64_t t = SDL_GetTicks();
  if (t - last_full > 2000) {
    last_full = t;
    pro_scaler_invalidate(scaler);
  }
  pro_scaler_draw(scaler, last->pixels, (size_t)last->pitch, mem + start, fix.line_length, last_border);
}

void pro_fb_present(SDL_Surface *surface, SDL_Color bg) {
  last = surface;
  last_border = (uint32_t)bg.r << 16 | (uint32_t)bg.g << 8 | bg.b;
  draw();
}

void pro_fb_toggle_view(void) {
  full_view = !full_view;
  pro_scaler_destroy(scaler);
  scaler = NULL;
  draw();
}

void pro_fb_close(void) {
  pro_scaler_destroy(scaler);
  scaler = NULL;
  last = NULL;
  if (mem) munmap(mem, mem_size);
  mem = NULL;
  if (fd >= 0) close(fd);
  fd = -1;
}
