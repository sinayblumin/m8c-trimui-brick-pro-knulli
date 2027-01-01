#include "pro_map.h"
#include <ctype.h>
#include <string.h>

static const struct { const char *name, *def; int code; } BUTTONS[PB_COUNT] = {
    // Codes come from Knulli's own es_input.cfg entry for "TRIMUI Brick Pro Controller".
    [PB_A] = {"BIND_A", "edit", 305},          [PB_B] = {"BIND_B", "option", 304},
    [PB_X] = {"BIND_X", "option+edit", 307},   [PB_Y] = {"BIND_Y", "none", 308},
    [PB_L1] = {"BIND_L1", "shift", 310},       [PB_R1] = {"BIND_R1", "play", 311},
    [PB_L2] = {"BIND_L2", "shift", 312},       [PB_R2] = {"BIND_R2", "play", 313},
    [PB_SELECT] = {"BIND_SELECT", "shift", 314}, [PB_START] = {"BIND_START", "play", 315},
    [PB_MENU] = {"BIND_MENU", "none", 316},    [PB_L3] = {"BIND_L3", "redraw", 317},
    [PB_R3] = {"BIND_R3", "view", 318},
};

static const struct { const char *name; uint16_t bits; } ACTIONS[] = {
    {"none", 0}, {"up", M8K_UP}, {"down", M8K_DOWN}, {"left", M8K_LEFT}, {"right", M8K_RIGHT},
    {"shift", M8K_SHIFT}, {"play", M8K_PLAY}, {"option", M8K_OPT}, {"edit", M8K_EDIT},
    {"view", PRO_ACT_VIEW}, {"redraw", PRO_ACT_REDRAW},
};

uint16_t pro_map_parse(const char *text, bool *ok) {
  uint16_t bits = 0;
  bool good = text != NULL && *text != '\0';
  while (good && *text) {
    char word[16];
    size_t n = 0;
    while (*text && *text != '+') {
      if (n + 1 < sizeof(word) && !isspace((unsigned char)*text))
        word[n++] = (char)tolower((unsigned char)*text);
      text++;
    }
    word[n] = '\0';
    if (*text == '+') text++;
    bool found = false;
    for (size_t i = 0; i < sizeof(ACTIONS) / sizeof(ACTIONS[0]); i++)
      if (strcmp(word, ACTIONS[i].name) == 0) { bits |= ACTIONS[i].bits; found = true; }
    good = found;
  }
  if (ok) *ok = good;
  return good ? bits : 0;
}

static uint16_t bind_or_default(const char *(*lookup)(const char *), const char *name, const char *def) {
  bool ok = false;
  const uint16_t bits = pro_map_parse(lookup ? lookup(name) : NULL, &ok);
  return ok ? bits : pro_map_parse(def, NULL);
}

void pro_map_init(pro_map *m, const char *(*lookup)(const char *)) {
  static const uint16_t DIR[4] = {M8K_UP, M8K_DOWN, M8K_LEFT, M8K_RIGHT};
  memset(m, 0, sizeof(*m));
  for (int i = 0; i < PB_COUNT; i++)
    m->bind[i] = bind_or_default(lookup, BUTTONS[i].name, BUTTONS[i].def);
  // Stick modes: "move" = arrows, "shift" = Shift + arrows (switch M8 screens), "off".
  static const char *const NAMES[PS_COUNT] = {"STICK_LEFT", "STICK_RIGHT"};
  static const char *const DEFS[PS_COUNT] = {"move", "shift"};
  for (int s = 0; s < PS_COUNT; s++) {
    const char *mode = lookup ? lookup(NAMES[s]) : NULL;
    if (!mode || (strcmp(mode, "move") && strcmp(mode, "shift") && strcmp(mode, "off"))) mode = DEFS[s];
    for (int d = 0; d < 4; d++)
      m->stick_bind[s][d] = !strcmp(mode, "off") ? 0
                            : (uint16_t)(DIR[d] | (!strcmp(mode, "shift") ? M8K_SHIFT : 0));
    m->stick_dir[s] = -1;
  }
}

int pro_map_code_to_button(int code) {
  for (int i = 0; i < PB_COUNT; i++)
    if (BUTTONS[i].code == code) return i;
  return -1;
}

unsigned pro_map_button(pro_map *m, int button, bool pressed) {
  if (button < 0 || button >= PB_COUNT || m->down[button] == pressed) return 0;
  m->down[button] = pressed;
  if (!pressed) return 0;
  // Menu+Start is Knulli's normal "leave the game" combination.
  if ((button == PB_START && m->down[PB_MENU]) || (button == PB_MENU && m->down[PB_START]))
    return PRO_ACT_QUIT;
  return m->bind[button] & (PRO_ACT_VIEW | PRO_ACT_REDRAW);
}

// Position as a percentage of half the travel, -100..100
static int percent(const pro_axis *a) {
  if (a->max <= a->min) return 0;
  const long long twice = 2LL * a->value - ((long long)a->min + a->max);
  return (int)(twice * 100 / ((long long)a->max - a->min));
}

void pro_map_axis(pro_map *m, int stick, int axis, int value) {
  m->axis[stick][axis].value = value;
  const int x = percent(&m->axis[stick][0]), y = percent(&m->axis[stick][1]);
  const int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
  const int cur = m->stick_dir[stick];
  // Press at 60 %, release at 40 %: no chatter around the threshold.
  if (cur >= 0) {
    const int along = cur == 0 ? -y : cur == 1 ? y : cur == 2 ? -x : x;
    const int across = cur < 2 ? ax : ay;
    // Keep the direction until released or clearly pushed onto the other axis.
    if (along >= 40 && !(across >= 60 && across > along + 15)) return;
  }
  if (ax < 60 && ay < 60) m->stick_dir[stick] = -1;
  else if (ay >= ax) m->stick_dir[stick] = y < 0 ? 0 : 1;
  else m->stick_dir[stick] = x < 0 ? 2 : 3;
}

uint8_t pro_map_keys(const pro_map *m) {
  unsigned keys = 0;
  if (m->down[PB_MENU]) return 0; // Menu combinations belong to Knulli, never to the M8
  for (int i = 0; i < PB_COUNT; i++)
    if (m->down[i]) keys |= m->bind[i];
  if (m->hat_y < 0) keys |= M8K_UP;
  if (m->hat_y > 0) keys |= M8K_DOWN;
  if (m->hat_x < 0) keys |= M8K_LEFT;
  if (m->hat_x > 0) keys |= M8K_RIGHT;
  for (int s = 0; s < PS_COUNT; s++)
    if (m->stick_dir[s] >= 0) keys |= m->stick_bind[s][m->stick_dir[s]];
  return (uint8_t)keys;
}

bool pro_map_panic_quit(pro_map *m, uint64_t now) {
  if (m->down[PB_MENU] && m->down[PB_START]) return true; // even if an event was missed
  if (!m->down[PB_L3] || !m->down[PB_R3]) { m->panic_since = 0; return false; }
  if (m->panic_since == 0) m->panic_since = now ? now : 1;
  return now - m->panic_since >= 2000;
}

uint8_t pro_map_stage(uint8_t sent, uint8_t want) {
  const uint8_t added = want & (uint8_t)~sent, removed = sent & (uint8_t)~want;
  if ((added & M8K_SHIFT) && (added & ~M8K_SHIFT)) return (uint8_t)((sent & want) | M8K_SHIFT);
  if ((removed & M8K_SHIFT) && (removed & ~M8K_SHIFT)) return (uint8_t)(want | M8K_SHIFT);
  return want;
}
