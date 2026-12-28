#pragma once

#include <pebble.h>

typedef enum {
  UI_DETAIL_USB = 0,
  UI_DETAIL_INVERTER,
  UI_DETAIL_CHARGING,
  UI_DETAIL_DISPLAY,
  UI_DETAIL_SYSTEM,
  UI_DETAIL_SCANNER,
  UI_DETAIL_KEYS,
  UI_DETAIL_RADIO,
} ui_detail_kind_t;

void ui_menu_push_main(void);
void ui_menu_push_detail(ui_detail_kind_t kind);
void ui_menu_refresh_all(void);
