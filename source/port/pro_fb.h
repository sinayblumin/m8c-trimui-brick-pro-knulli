#ifndef PRO_FB_H
#define PRO_FB_H
#include <SDL3/SDL.h>
bool pro_fb_init(const char *path);
void pro_fb_present(SDL_Surface *surface, SDL_Color background);
void pro_fb_toggle_view(void);
void pro_fb_close(void);
#endif
