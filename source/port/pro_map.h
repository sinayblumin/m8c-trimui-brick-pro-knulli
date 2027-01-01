// Pure input logic for the TrimUI Brick Pro: kernel key codes -> M8 key bits. No I/O, unit tested.
#ifndef PRO_MAP_H
#define PRO_MAP_H
#include <stdbool.h>
#include <stdint.h>

// M8 key bits (same values as keycodes_t in m8c's input.h)
enum { M8K_EDIT = 1, M8K_OPT = 2, M8K_RIGHT = 4, M8K_PLAY = 8,
       M8K_SHIFT = 16, M8K_DOWN = 32, M8K_UP = 64, M8K_LEFT = 128 };
enum { PRO_ACT_VIEW = 0x100, PRO_ACT_REDRAW = 0x200, PRO_ACT_QUIT = 0x400 };

typedef enum { PB_A, PB_B, PB_X, PB_Y, PB_L1, PB_R1, PB_L2, PB_R2, PB_SELECT, PB_START,
               PB_MENU, PB_L3, PB_R3, PB_COUNT } pro_button;
typedef enum { PS_LEFT, PS_RIGHT, PS_COUNT } pro_stick;

typedef struct {
  int min, max;   // from EVIOCGABS; min >= max disables the axis
  int value;
} pro_axis;

typedef struct {
  uint16_t bind[PB_COUNT];
  uint16_t stick_bind[PS_COUNT][4]; // up, down, left, right
  bool down[PB_COUNT];
  int hat_x, hat_y;
  pro_axis axis[PS_COUNT][2]; // x, y
  int stick_dir[PS_COUNT];    // -1 centred, else 0..3
  uint64_t panic_since;       // L3+R3 held since (ms), 0 = not held
} pro_map;

void pro_map_init(pro_map *m, const char *(*lookup)(const char *name));
int pro_map_code_to_button(int evdev_code);            // -1 if unknown
uint16_t pro_map_parse(const char *text, bool *ok);
unsigned pro_map_button(pro_map *m, int button, bool pressed); // returns PRO_ACT_* fired
void pro_map_axis(pro_map *m, int stick, int axis, int value);
uint8_t pro_map_keys(const pro_map *m);
bool pro_map_panic_quit(pro_map *m, uint64_t now_ms);  // Menu+Start, or L3+R3 held for 2 s
// Shift must reach the M8 before the key it modifies and leave after it.
uint8_t pro_map_stage(uint8_t sent, uint8_t want);
#endif
