#include "ui_dashboard.h"
#include "ui_menu.h"
#include "anker_ble.h"
#include "anker_c1000.h"
#include "anker_creds.h"
#include <stdio.h>

static Window *s_window;
static Layer *s_canvas;

static GColor soc_color(uint8_t pct, bool charging) {
#if defined(PBL_COLOR)
  if (charging) return GColorCyan;
  if (pct <= 15) return GColorRed;
  if (pct <= 35) return GColorChromeYellow;
  return GColorBrightGreen;
#else
  (void)pct;
  (void)charging;
  return GColorWhite;
#endif
}

static GColor status_badge_color(anker_ble_state_t st) {
#if defined(PBL_COLOR)
  switch (st) {
    case ANKER_BLE_STREAMING:   return GColorIslamicGreen;
    case ANKER_BLE_PAIR_WAIT:   return GColorOrange;
    case ANKER_BLE_NEGOTIATING:
    case ANKER_BLE_DISCOVERING:
    case ANKER_BLE_CONNECTING:
    case ANKER_BLE_SCANNING:    return GColorCobaltBlue;
    case ANKER_BLE_ERROR:
    case ANKER_BLE_UNSUPPORTED: return GColorDarkCandyAppleRed;
    default:                    return GColorDarkGray;
  }
#else
  (void)st;
  return GColorWhite;
#endif
}

static uint16_t total_usb_watts(const anker_c1000_state_t *t) {
  return (uint16_t)(t->pd1_output_w + t->pd2_output_w +
                    t->usb1_output_w + t->usb2_output_w +
                    t->usb3_output_w + t->usb4_output_w);
}

#if defined(PBL_ROUND)
static void draw_round(GContext *ctx, GRect b) {
  const anker_c1000_state_t *t = anker_ble_telemetry();
  const anker_creds_t *cr = anker_creds_get();
  anker_ble_state_t bst = anker_ble_get_state();

  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  /* Outer battery ring */
  GRect ring_rect = grect_inset(b, GEdgeInsets(4));
  graphics_context_set_fill_color(ctx, GColorDarkGray);
  graphics_fill_radial(ctx, ring_rect, GOvalScaleModeFitCircle, 8, 0, TRIG_MAX_ANGLE);

  if (t->valid) {
    int32_t sweep = (int32_t)((uint32_t)t->battery_pct * TRIG_MAX_ANGLE / 100u);
    graphics_context_set_fill_color(ctx, soc_color(t->battery_pct, t->bms_state_major == 2));
    graphics_fill_radial(ctx, ring_rect, GOvalScaleModeFitCircle, 8, 0, sweep);
  }

  /* Top status pill */
  const char *st_txt = anker_ble_state_str();
  char top_buf[28];
  if (bst == ANKER_BLE_PAIR_WAIT) {
    snprintf(top_buf, sizeof(top_buf), "PRESS BTN %us", (unsigned)anker_ble_pair_remaining_s());
  } else if (bst == ANKER_BLE_STREAMING) {
    snprintf(top_buf, sizeof(top_buf), "C1000 %s", anker_bms_state_str(t->bms_state_major));
  } else {
    snprintf(top_buf, sizeof(top_buf), "%s", st_txt);
  }

  GRect pill = GRect(b.size.w / 2 - 68, 22, 136, 20);
  graphics_context_set_fill_color(ctx, status_badge_color(bst));
  graphics_fill_rect(ctx, pill, 10, GCornersAll);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, top_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(pill.origin.x, pill.origin.y + 1, pill.size.w, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  if (!t->valid) {
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, "SOLIX C1000", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                       GRect(20, 78, b.size.w - 40, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    graphics_context_set_text_color(ctx, GColorLightGray);
    graphics_draw_text(ctx, anker_ble_status_detail(), fonts_get_system_font(FONT_KEY_GOTHIC_18),
                       GRect(22, 114, b.size.w - 44, 44),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    char key_line[32];
    snprintf(key_line, sizeof(key_line), "Key: %s", anker_key_mode_str(cr->key_mode));
    graphics_draw_text(ctx, key_line, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(24, 168, b.size.w - 48, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, "SEL: Menu  HOLD: Conn", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(24, 204, b.size.w - 48, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    return;
  }

  /* Center SoC + Temp + Remaining */
  char soc_buf[12];
  snprintf(soc_buf, sizeof(soc_buf), "%u%%", (unsigned)t->battery_pct);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, soc_buf, fonts_get_system_font(FONT_KEY_LECO_38_BOLD_NUMBERS),
                     GRect(20, 44, b.size.w - 40, 44),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  char rem_s[16], tmp_s[12], sub_buf[36];
  anker_format_remaining(t->remaining_tenths_h, rem_s, sizeof(rem_s));
  anker_format_temp(t->bms_temp_major_c, cr->temp_unit_pref, t->temp_unit, tmp_s, sizeof(tmp_s));
  snprintf(sub_buf, sizeof(sub_buf), "%s  |  %s", rem_s, tmp_s);
  graphics_context_set_text_color(ctx, GColorLightGray);
  graphics_draw_text(ctx, sub_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(24, 90, b.size.w - 48, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  /* Divider */
  graphics_context_set_stroke_color(ctx, GColorDarkGray);
  graphics_draw_line(ctx, GPoint(26, 118), GPoint(b.size.w - 26, 118));
  graphics_draw_line(ctx, GPoint(b.size.w / 2, 122), GPoint(b.size.w / 2, 166));

  /* IN vs OUT */
  char in_buf[16], out_buf[16];
  snprintf(in_buf, sizeof(in_buf), "%uW", (unsigned)t->total_input_w);
  snprintf(out_buf, sizeof(out_buf), "%uW", (unsigned)t->total_output_w);

  graphics_context_set_text_color(ctx, GColorBrightGreen);
  graphics_draw_text(ctx, "IN", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(24, 120, b.size.w / 2 - 28, 16),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, in_buf, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(20, 134, b.size.w / 2 - 24, 28),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_context_set_text_color(ctx, GColorChromeYellow);
  graphics_draw_text(ctx, "OUT", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(b.size.w / 2 + 4, 120, b.size.w / 2 - 28, 16),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, out_buf, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(b.size.w / 2 + 4, 134, b.size.w / 2 - 24, 28),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  /* AC / DC / USB strip */
  char strip[44];
  snprintf(strip, sizeof(strip), "AC:%s  DC:%s  USB:%uW",
           t->ac_output_enabled ? "ON" : "OFF",
           t->car_output_enabled ? "ON" : "OFF",
           (unsigned)total_usb_watts(t));
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, strip, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(26, 174, b.size.w - 52, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  char lim_buf[36];
  snprintf(lim_buf, sizeof(lim_buf), "AC Lim %uW | Solar %uW",
           (unsigned)t->ac_charge_limit_w, (unsigned)t->solar_input_w);
  graphics_context_set_text_color(ctx, GColorLightGray);
  graphics_draw_text(ctx, lim_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(34, 196, b.size.w - 68, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_draw_text(ctx, "UP:Inv  SEL:Menu  DN:USB", fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(36, 218, b.size.w - 72, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}
#else
static void draw_rect(GContext *ctx, GRect b) {
  const anker_c1000_state_t *t = anker_ble_telemetry();
  const anker_creds_t *cr = anker_creds_get();
  anker_ble_state_t bst = anker_ble_get_state();
  const bool large = (b.size.w >= 180); /* emery 200x228 vs flint 144x168 */

#if defined(PBL_COLOR)
  GColor bg = GColorBlack;
  GColor fg = GColorWhite;
  GColor dim = GColorLightGray;
  GColor card_bg = GColorOxfordBlue;
  GColor in_col = GColorBrightGreen;
  GColor out_col = GColorChromeYellow;
#else
  GColor bg = GColorBlack;
  GColor fg = GColorWhite;
  GColor dim = GColorWhite;
  GColor card_bg = GColorBlack;
  GColor in_col = GColorWhite;
  GColor out_col = GColorWhite;
#endif

  graphics_context_set_fill_color(ctx, bg);
  graphics_fill_rect(ctx, b, 0, GCornerNone);

  /* Header bar */
  int hdr_h = large ? 24 : 20;
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(status_badge_color(bst), GColorWhite));
  graphics_fill_rect(ctx, GRect(0, 0, b.size.w, hdr_h), 0, GCornerNone);

  char hdr_left[24];
  if (bst == ANKER_BLE_PAIR_WAIT) {
    snprintf(hdr_left, sizeof(hdr_left), "PRESS BTN (%us)", (unsigned)anker_ble_pair_remaining_s());
  } else {
    snprintf(hdr_left, sizeof(hdr_left), "C1000 %s", anker_ble_state_str());
  }
  graphics_context_set_text_color(ctx, PBL_IF_COLOR_ELSE(GColorWhite, GColorBlack));
  graphics_draw_text(ctx, hdr_left,
                     fonts_get_system_font(large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD),
                     GRect(4, large ? 1 : 1, b.size.w - 8, hdr_h),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

  if (!t->valid) {
    graphics_context_set_text_color(ctx, fg);
    graphics_draw_text(ctx, anker_ble_device_name(),
                       fonts_get_system_font(large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                       GRect(6, hdr_h + 14, b.size.w - 12, 30),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    graphics_context_set_text_color(ctx, dim);
    graphics_draw_text(ctx, anker_ble_status_detail(),
                       fonts_get_system_font(large ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14),
                       GRect(6, hdr_h + 46, b.size.w - 12, 42),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

    char meta[40];
    char fp[12];
    anker_creds_pubkey_fingerprint(fp);
    snprintf(meta, sizeof(meta), "%s (%s)", anker_key_mode_str(cr->key_mode), fp);
    graphics_draw_text(ctx, meta, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(4, b.size.h - (large ? 44 : 36), b.size.w - 8, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    graphics_draw_text(ctx, "SEL: Menu | HOLD: Conn",
                       fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(4, b.size.h - 20, b.size.w - 8, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    return;
  }

  /* SoC + BMS status + Temp */
  int y = hdr_h + (large ? 4 : 2);
  char soc_buf[12];
  snprintf(soc_buf, sizeof(soc_buf), "%u%%", (unsigned)t->battery_pct);
  graphics_context_set_text_color(ctx, fg);
  graphics_draw_text(ctx, soc_buf,
                     fonts_get_system_font(large ? FONT_KEY_LECO_32_BOLD_NUMBERS : FONT_KEY_GOTHIC_28_BOLD),
                     GRect(6, y, large ? 96 : 68, large ? 36 : 30),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);

  char rem_s[16], tmp_s[12], right1[24], right2[32];
  anker_format_remaining(t->remaining_tenths_h, rem_s, sizeof(rem_s));
  anker_format_temp(t->bms_temp_major_c, cr->temp_unit_pref, t->temp_unit, tmp_s, sizeof(tmp_s));
  snprintf(right1, sizeof(right1), "%s", anker_bms_state_str(t->bms_state_major));
  snprintf(right2, sizeof(right2), "%s  %s", rem_s, tmp_s);

  int rx = large ? 102 : 72;
  graphics_context_set_text_color(ctx, dim);
  graphics_draw_text(ctx, right1,
                     fonts_get_system_font(large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD),
                     GRect(rx, y + 1, b.size.w - rx - 6, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);
  graphics_draw_text(ctx, right2,
                     fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(rx, y + (large ? 20 : 16), b.size.w - rx - 6, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentRight, NULL);

  /* Battery bar */
  int bar_y = y + (large ? 42 : 34);
  int bar_h = large ? 12 : 9;
  GRect bar = GRect(6, bar_y, b.size.w - 12, bar_h);
  graphics_context_set_stroke_color(ctx, fg);
  graphics_draw_round_rect(ctx, bar, 3);
  int fill_w = (int)((bar.size.w - 4) * t->battery_pct / 100);
  if (fill_w > 0) {
    graphics_context_set_fill_color(ctx, soc_color(t->battery_pct, t->bms_state_major == 2));
    graphics_fill_rect(ctx, GRect(bar.origin.x + 2, bar.origin.y + 2, fill_w, bar_h - 4), 2, GCornersAll);
  }

  /* Two-column IN / OUT cards */
  int card_y = bar_y + bar_h + (large ? 8 : 5);
  int card_h = large ? 60 : 44;
  int half_w = (b.size.w - 18) / 2;
  GRect c_in = GRect(6, card_y, half_w, card_h);
  GRect c_out = GRect(12 + half_w, card_y, half_w, card_h);

  graphics_context_set_fill_color(ctx, card_bg);
  graphics_fill_rect(ctx, c_in, 4, GCornersAll);
  graphics_fill_rect(ctx, c_out, 4, GCornersAll);
#if !defined(PBL_COLOR)
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_draw_round_rect(ctx, c_in, 4);
  graphics_draw_round_rect(ctx, c_out, 4);
#endif

  char in_w[16], out_w[16], in_sub[24], out_sub[24];
  snprintf(in_w, sizeof(in_w), "%uW", (unsigned)t->total_input_w);
  snprintf(out_w, sizeof(out_w), "%uW", (unsigned)t->total_output_w);
  snprintf(in_sub, sizeof(in_sub), "AC%u S%u", (unsigned)t->ac_input_w, (unsigned)t->solar_input_w);
  snprintf(out_sub, sizeof(out_sub), "AC%u U%u", (unsigned)t->ac_output_w, (unsigned)total_usb_watts(t));

  graphics_context_set_text_color(ctx, in_col);
  graphics_draw_text(ctx, "IN", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(c_in.origin.x, c_in.origin.y + 1, c_in.size.w, 16),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, in_w,
                     fonts_get_system_font(large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                     GRect(c_in.origin.x, c_in.origin.y + (large ? 14 : 13), c_in.size.w, 26),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  if (large) {
    graphics_context_set_text_color(ctx, dim);
    graphics_draw_text(ctx, in_sub, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(c_in.origin.x, c_in.origin.y + 42, c_in.size.w, 16),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }

  graphics_context_set_text_color(ctx, out_col);
  graphics_draw_text(ctx, "OUT", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(c_out.origin.x, c_out.origin.y + 1, c_out.size.w, 16),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, out_w,
                     fonts_get_system_font(large ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD),
                     GRect(c_out.origin.x, c_out.origin.y + (large ? 14 : 13), c_out.size.w, 26),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  if (large) {
    graphics_context_set_text_color(ctx, dim);
    graphics_draw_text(ctx, out_sub, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(c_out.origin.x, c_out.origin.y + 42, c_out.size.w, 16),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }

  /* Bottom port summary + charge limit */
  int foot_y = card_y + card_h + (large ? 8 : 5);
  char line1[36], line2[36];
  snprintf(line1, sizeof(line1), "AC:%s DC:%s USB:%uW",
           t->ac_output_enabled ? "ON" : "OFF",
           t->car_output_enabled ? "ON" : "OFF",
           (unsigned)total_usb_watts(t));
  snprintf(line2, sizeof(line2), "Lim:%uW  UP:Inv DN:USB",
           (unsigned)t->ac_charge_limit_w);

  graphics_context_set_text_color(ctx, fg);
  graphics_draw_text(ctx, line1,
                     fonts_get_system_font(large ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_14_BOLD),
                     GRect(4, foot_y, b.size.w - 8, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_context_set_text_color(ctx, dim);
  graphics_draw_text(ctx, line2, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(4, b.size.h - (large ? 24 : 18), b.size.w - 8, 18),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}
#endif

static void prv_canvas_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
#if defined(PBL_ROUND)
  draw_round(ctx, b);
#else
  draw_rect(ctx, b);
#endif
}

static void prv_select_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  ui_menu_push_main();
}

static void prv_select_long_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  anker_ble_state_t st = anker_ble_get_state();
  if (st == ANKER_BLE_STREAMING) {
    anker_ble_poll_now();
    vibes_short_pulse();
  } else {
    anker_ble_connect_target();
  }
}

static void prv_up_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  ui_menu_push_detail(UI_DETAIL_INVERTER);
}

static void prv_down_click(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  (void)context;
  ui_menu_push_detail(UI_DETAIL_USB);
}

static void prv_click_config(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click);
  window_long_click_subscribe(BUTTON_ID_SELECT, 600, prv_select_long_click, NULL);
  window_single_click_subscribe(BUTTON_ID_UP, prv_up_click);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_down_click);
}

static void prv_window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);
  s_canvas = layer_create(bounds);
  layer_set_update_proc(s_canvas, prv_canvas_update);
  layer_add_child(root, s_canvas);
}

static void prv_window_unload(Window *window) {
  (void)window;
  if (s_canvas) {
    layer_destroy(s_canvas);
    s_canvas = NULL;
  }
}

Window *ui_dashboard_create(void) {
  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_click_config_provider(s_window, prv_click_config);
  window_set_window_handlers(s_window, (WindowHandlers){
    .load = prv_window_load,
    .unload = prv_window_unload,
  });
  return s_window;
}

void ui_dashboard_destroy(void) {
  if (s_window) {
    window_destroy(s_window);
    s_window = NULL;
  }
}

void ui_dashboard_refresh(void) {
  if (s_canvas) {
    layer_mark_dirty(s_canvas);
  }
}
