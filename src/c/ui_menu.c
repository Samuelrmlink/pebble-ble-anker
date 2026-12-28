#include "ui_menu.h"
#include "anker_ble.h"
#include "anker_c1000.h"
#include "anker_creds.h"
#include "sdk_compat/wristla_compat.h"
#include <stdio.h>
#include <string.h>

/* ---- Confirmation modal for dangerous AC OFF toggle ---- */
typedef void (*confirm_cb_t)(void);
static Window *s_confirm_win;
static Layer *s_confirm_layer;
static char s_confirm_title[28];
static char s_confirm_body[80];
static confirm_cb_t s_confirm_cb;

static void prv_confirm_draw(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkCandyAppleRed, GColorBlack));
  graphics_fill_rect(ctx, b, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);

  int pad = PBL_IF_ROUND_ELSE(28, 10);
  graphics_draw_text(ctx, s_confirm_title, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(pad, PBL_IF_ROUND_ELSE(36, 16), b.size.w - 2 * pad, 30),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, s_confirm_body, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                     GRect(pad, PBL_IF_ROUND_ELSE(76, 52), b.size.w - 2 * pad, 80),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, "UP: Confirm  DN: Cancel", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(pad, b.size.h - PBL_IF_ROUND_ELSE(56, 28), b.size.w - 2 * pad, 22),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static void prv_confirm_yes(ClickRecognizerRef r, void *ctx) {
  (void)r; (void)ctx;
  confirm_cb_t cb = s_confirm_cb;
  s_confirm_cb = NULL;
  window_stack_pop(true);
  if (cb) cb();
}

static void prv_confirm_no(ClickRecognizerRef r, void *ctx) {
  (void)r; (void)ctx;
  s_confirm_cb = NULL;
  window_stack_pop(true);
}

static void prv_confirm_clicks(void *ctx) {
  (void)ctx;
  window_single_click_subscribe(BUTTON_ID_UP, prv_confirm_yes);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_confirm_no);
}

static void prv_confirm_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_confirm_layer = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_confirm_layer, prv_confirm_draw);
  layer_add_child(root, s_confirm_layer);
}

static void prv_confirm_unload(Window *w) {
  if (s_confirm_layer) {
    layer_destroy(s_confirm_layer);
    s_confirm_layer = NULL;
  }
  window_destroy(w);
  s_confirm_win = NULL;
}

static void push_confirm(const char *title, const char *body, confirm_cb_t cb) {
  if (s_confirm_win) return;
  strncpy(s_confirm_title, title, sizeof(s_confirm_title) - 1);
  s_confirm_title[sizeof(s_confirm_title) - 1] = 0;
  strncpy(s_confirm_body, body, sizeof(s_confirm_body) - 1);
  s_confirm_body[sizeof(s_confirm_body) - 1] = 0;
  s_confirm_cb = cb;

  s_confirm_win = window_create();
  window_set_click_config_provider(s_confirm_win, prv_confirm_clicks);
  window_set_window_handlers(s_confirm_win, (WindowHandlers){
    .load = prv_confirm_load,
    .unload = prv_confirm_unload,
  });
  window_stack_push(s_confirm_win, true);
}

static void do_ac_off(void) {
  anker_ble_send_setter(ANKER_SET_AC_OUTPUT, 1, 0);
  vibes_short_pulse();
}

static void toggle_ac_output(void) {
  const anker_c1000_state_t *t = anker_ble_telemetry();
  if (t->ac_output_enabled) {
    push_confirm("Turn AC OFF?", "Connected AC loads will lose power.", do_ac_off);
  } else {
    anker_ble_send_setter(ANKER_SET_AC_OUTPUT, 1, 1);
    vibes_short_pulse();
  }
}

static void step_ac_charge_limit(void) {
  const anker_c1000_state_t *t = anker_ble_telemetry();
  uint16_t cur = t->ac_charge_limit_w;
  uint16_t next = (cur < 200 || cur >= 1300) ? 200 : (uint16_t)(((cur / 100) + 1) * 100);
  anker_ble_send_setter(ANKER_SET_AC_CHARGE_POWER_W, 2, next);
  vibes_short_pulse();
}

static void style_menu(MenuLayer *ml) {
#if defined(PBL_COLOR)
  menu_layer_set_normal_colors(ml, GColorBlack, GColorWhite);
  menu_layer_set_highlight_colors(ml, GColorCobaltBlue, GColorWhite);
#else
  menu_layer_set_normal_colors(ml, GColorBlack, GColorWhite);
  menu_layer_set_highlight_colors(ml, GColorWhite, GColorBlack);
#endif
}

/* ---- Detail Menu Window ---- */
typedef struct {
  Window *win;
  MenuLayer *ml;
  ui_detail_kind_t kind;
} detail_win_t;

static detail_win_t s_detail;
static Window *s_main_win;
static MenuLayer *s_main_ml;

static uint16_t detail_num_rows(MenuLayer *ml, uint16_t section, void *ctx) {
  (void)ml; (void)section;
  detail_win_t *d = (detail_win_t *)ctx;
  switch (d->kind) {
    case UI_DETAIL_USB:      return 7;
    case UI_DETAIL_INVERTER: return 9;
    case UI_DETAIL_CHARGING: return 9;
    case UI_DETAIL_DISPLAY:  return 7;
    case UI_DETAIL_SYSTEM:   return 9;
    case UI_DETAIL_SCANNER:  return (uint16_t)(1 + anker_ble_scan_count());
    case UI_DETAIL_KEYS:     return 7;
    case UI_DETAIL_RADIO:    return 6;
    default:                 return 0;
  }
}

static const char *detail_title_str(ui_detail_kind_t k) {
  switch (k) {
    case UI_DETAIL_USB:      return "USB Ports";
    case UI_DETAIL_INVERTER: return "Inverter & DC";
    case UI_DETAIL_CHARGING: return "Charging & Limits";
    case UI_DETAIL_DISPLAY:  return "Display & Power";
    case UI_DETAIL_SYSTEM:   return "System & Faults";
    case UI_DETAIL_SCANNER:  return "Scan Anker BLE";
    case UI_DETAIL_KEYS:     return "Keys & Pairing";
    case UI_DETAIL_RADIO:    return "BLE Radio Stats";
    default:                 return "Details";
  }
}

static int16_t detail_header_height(MenuLayer *ml, uint16_t section, void *ctx) {
  (void)ml; (void)section; (void)ctx;
  return MENU_CELL_BASIC_HEADER_HEIGHT;
}

static void detail_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *data) {
  (void)section;
  detail_win_t *d = (detail_win_t *)data;
  menu_cell_basic_header_draw(ctx, cell, detail_title_str(d->kind));
}

static void detail_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  detail_win_t *d = (detail_win_t *)data;
  const anker_c1000_state_t *t = anker_ble_telemetry();
  const anker_creds_t *cr = anker_creds_get();
  char title[40];
  char sub[40];
  title[0] = 0;
  sub[0] = 0;

  switch (d->kind) {
    case UI_DETAIL_USB: {
      const char *names[6] = { "USB-C1 (PD1)", "USB-C2 (PD2)", "USB-A1", "USB-A2", "USB-A3", "USB-A4" };
      uint16_t pw[6] = { t->pd1_output_w, t->pd2_output_w, t->usb1_output_w,
                         t->usb2_output_w, t->usb3_output_w, t->usb4_output_w };
      uint8_t st[6] = { t->pd1_work_state, t->pd2_work_state, t->usb1_work_state,
                        t->usb2_work_state, t->usb3_work_state, t->usb4_work_state };
      if (idx->row < 6) {
        snprintf(title, sizeof(title), "%s", names[idx->row]);
        snprintf(sub, sizeof(sub), "%u W (%s #%u)",
                 (unsigned)pw[idx->row], anker_port_state_str(st[idx->row], pw[idx->row]),
                 (unsigned)st[idx->row]);
      } else {
        uint16_t tot = (uint16_t)(pw[0] + pw[1] + pw[2] + pw[3] + pw[4] + pw[5]);
        snprintf(title, sizeof(title), "Total USB Output");
        snprintf(sub, sizeof(sub), "%u W across 6 ports", (unsigned)tot);
      }
      break;
    }

    case UI_DETAIL_INVERTER: {
      char tbuf[16];
      switch (idx->row) {
        case 0:
          snprintf(title, sizeof(title), "AC Inverter");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->ac_output_enabled ? "ON" : "OFF");
          break;
        case 1:
          snprintf(title, sizeof(title), "AC Output Power");
          snprintf(sub, sizeof(sub), "%u W", (unsigned)t->ac_output_w);
          break;
        case 2:
          snprintf(title, sizeof(title), "AC Frequency");
          snprintf(sub, sizeof(sub), "%u Hz (wait %us)", (unsigned)t->ac_frequency_hz,
                   (unsigned)t->inverter_wait_time);
          break;
        case 3:
          snprintf(title, sizeof(title), "Smart AC Auto-Off");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->smart_ac_output ? "ON" : "OFF");
          break;
        case 4:
          anker_format_timer(t->ac_countdown_s, tbuf, sizeof(tbuf));
          snprintf(title, sizeof(title), "AC Shutoff Timer");
          snprintf(sub, sizeof(sub), "%s", tbuf);
          break;
        case 5:
          snprintf(title, sizeof(title), "DC / Car Output");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->car_output_enabled ? "ON" : "OFF");
          break;
        case 6:
          snprintf(title, sizeof(title), "DC Output Power");
          snprintf(sub, sizeof(sub), "%u W (%s)", (unsigned)t->car1_output_w,
                   anker_port_state_str(t->car1_work_state, t->car1_output_w));
          break;
        case 7:
          snprintf(title, sizeof(title), "Car Power Saving");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->car_power_saving ? "ON" : "OFF");
          break;
        case 8:
          anker_format_timer(t->car_countdown_s, tbuf, sizeof(tbuf));
          snprintf(title, sizeof(title), "DC Shutoff Timer");
          snprintf(sub, sizeof(sub), "%s", tbuf);
          break;
      }
      break;
    }

    case UI_DETAIL_CHARGING: {
      char rem[16];
      switch (idx->row) {
        case 0:
          snprintf(title, sizeof(title), "Total Input");
          snprintf(sub, sizeof(sub), "%u W (%s)", (unsigned)t->total_input_w,
                   anker_charge_src_str(t->charge_source_state));
          break;
        case 1:
          snprintf(title, sizeof(title), "AC Charge Speed");
          snprintf(sub, sizeof(sub), "%u W (cable %s)", (unsigned)t->ac_input_w,
                   t->ac_cable_plugged ? "in" : "out");
          break;
        case 2:
          snprintf(title, sizeof(title), "DC / Solar Speed");
          snprintf(sub, sizeof(sub), "%u W", (unsigned)t->solar_input_w);
          break;
        case 3:
          snprintf(title, sizeof(title), "AC Charge Limit");
          snprintf(sub, sizeof(sub), "%u W (tap +100W)", (unsigned)t->ac_charge_limit_w);
          break;
        case 4:
          snprintf(title, sizeof(title), "Ultra-Fast Charge");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->ultra_fast_charging ? "ON" : "OFF");
          break;
        case 5:
          anker_format_remaining(t->remaining_tenths_h, rem, sizeof(rem));
          snprintf(title, sizeof(title), "BMS State");
          snprintf(sub, sizeof(sub), "%s | Rem %s", anker_bms_state_str(t->bms_state_major), rem);
          break;
        case 6:
          snprintf(title, sizeof(title), "Work Limits (Maj)");
          snprintf(sub, sizeof(sub), "%s", t->work_limits_major[0] ? t->work_limits_major : "--");
          break;
        case 7:
          snprintf(title, sizeof(title), "Work Limits (Min)");
          snprintf(sub, sizeof(sub), "%s", t->work_limits_minor[0] ? t->work_limits_minor : "--");
          break;
        case 8:
          snprintf(title, sizeof(title), "Expansion Pack");
          if (t->sub_battery_present) {
            char mt[12];
            anker_format_temp(t->bms_temp_minor_c, cr->temp_unit_pref, t->temp_unit, mt, sizeof(mt));
            snprintf(sub, sizeof(sub), "%u%% | %s", (unsigned)t->battery_pct_minor, mt);
          } else {
            snprintf(sub, sizeof(sub), "Not connected");
          }
          break;
      }
      break;
    }

    case UI_DETAIL_DISPLAY: {
      switch (idx->row) {
        case 0:
          snprintf(title, sizeof(title), "C1000 Display");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->screen_enabled ? "ON" : "OFF");
          break;
        case 1:
          snprintf(title, sizeof(title), "Ambient Light");
          snprintf(sub, sizeof(sub), "%s (tap to cycle)", anker_ambient_str(t->ambient_light));
          break;
        case 2:
          snprintf(title, sizeof(title), "LCD Brightness");
          snprintf(sub, sizeof(sub), "%s (tap to cycle)", anker_brightness_str(t->lcd_brightness));
          break;
        case 3:
          snprintf(title, sizeof(title), "Temp Unit");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->temp_unit == 1 ? "Fahrenheit" : "Celsius");
          break;
        case 4:
          snprintf(title, sizeof(title), "Port Memory");
          snprintf(sub, sizeof(sub), "%s (tap to toggle)", t->output_port_memory ? "ON" : "OFF");
          break;
        case 5:
          snprintf(title, sizeof(title), "Device Auto-Off");
          if (t->device_timeout_min == 0) snprintf(sub, sizeof(sub), "Never");
          else snprintf(sub, sizeof(sub), "%u min", (unsigned)t->device_timeout_min);
          break;
        case 6:
          snprintf(title, sizeof(title), "Screen Timeout");
          snprintf(sub, sizeof(sub), "%u sec", (unsigned)t->screen_timeout_s);
          break;
      }
      break;
    }

    case UI_DETAIL_SYSTEM: {
      char t1[12], t2[12];
      anker_format_temp(t->bms_temp_major_c, cr->temp_unit_pref, t->temp_unit, t1, sizeof(t1));
      anker_format_temp(t->bms_temp_minor_c, cr->temp_unit_pref, t->temp_unit, t2, sizeof(t2));
      switch (idx->row) {
        case 0:
          snprintf(title, sizeof(title), "Serial Number");
          snprintf(sub, sizeof(sub), "%s", t->serial_number[0] ? t->serial_number : "--");
          break;
        case 1:
          snprintf(title, sizeof(title), "Firmware");
          snprintf(sub, sizeof(sub), "FW %u / Sub %u", (unsigned)t->firmware_version,
                   (unsigned)t->sub_package_version);
          break;
        case 2:
          snprintf(title, sizeof(title), "Inverter FW");
          snprintf(sub, sizeof(sub), "%u (volt type %u)", (unsigned)t->inverter_fw,
                   (unsigned)t->voltage_type);
          break;
        case 3:
          snprintf(title, sizeof(title), "Battery Temp");
          snprintf(sub, sizeof(sub), "Main %s / Sub %s", t1, t2);
          break;
        case 4:
          snprintf(title, sizeof(title), "Faults (Maj/Min)");
          snprintf(sub, sizeof(sub), "0x%X / 0x%X", (unsigned)t->fault_major, (unsigned)t->fault_minor);
          break;
        case 5:
          snprintf(title, sizeof(title), "Device Error");
          snprintf(sub, sizeof(sub), "Code %u", (unsigned)t->device_error_code);
          break;
        case 6:
          snprintf(title, sizeof(title), "Power Saving");
          snprintf(sub, sizeof(sub), "Mode %u", (unsigned)t->power_saving_mode);
          break;
        case 7:
          snprintf(title, sizeof(title), "Reports Rx");
          snprintf(sub, sizeof(sub), "%lu frames", (unsigned long)t->report_count);
          break;
        case 8:
          snprintf(title, sizeof(title), "Device MAC");
          snprintf(sub, sizeof(sub), "%s", anker_ble_device_mac()[0] ? anker_ble_device_mac() : "--");
          break;
      }
      break;
    }

    case UI_DETAIL_SCANNER: {
      if (idx->row == 0) {
        bool scanning = (anker_ble_get_state() == ANKER_BLE_SCANNING);
        snprintf(title, sizeof(title), scanning ? "Stop Scan" : "Scan Again");
        snprintf(sub, sizeof(sub), "%u Anker found", (unsigned)anker_ble_scan_count());
      } else {
        const anker_scan_item_t *it = anker_ble_scan_item((size_t)(idx->row - 1));
        if (it) {
          char mac[18];
          anker_format_mac(it->addr.bytes, mac);
          snprintf(title, sizeof(title), "%s",
                   it->adv.model_name[0] ? it->adv.model_name : it->adv.product_type);
          snprintf(sub, sizeof(sub), "%s %ddBm", mac, (int)it->rssi);
        }
      }
      break;
    }

    case UI_DETAIL_KEYS: {
      char fp[12], mac[18];
      anker_creds_pubkey_fingerprint(fp);
      if (cr->has_target_mac) anker_format_mac(cr->target_mac, mac);
      else snprintf(mac, sizeof(mac), "Auto-Scan");
      switch (idx->row) {
        case 0:
          snprintf(title, sizeof(title), "Key Mode");
          snprintf(sub, sizeof(sub), "%s", anker_key_mode_str(cr->key_mode));
          break;
        case 1:
          snprintf(title, sizeof(title), "PubKey ID");
          snprintf(sub, sizeof(sub), "%s (P-256)", fp);
          break;
        case 2:
          snprintf(title, sizeof(title), "User ID");
          snprintf(sub, sizeof(sub), "%.16s...", cr->user_id);
          break;
        case 3:
          snprintf(title, sizeof(title), "Target MAC");
          snprintf(sub, sizeof(sub), "%s", mac);
          break;
        case 4:
          snprintf(title, sizeof(title), "Gen Local Key");
          snprintf(sub, sizeof(sub), "New P-256 + Guest ID");
          break;
        case 5:
          snprintf(title, sizeof(title), "Clear Credentials");
          snprintf(sub, sizeof(sub), "Wipe saved key + ID");
          break;
        case 6:
          snprintf(title, sizeof(title), "Clear Target MAC");
          snprintf(sub, sizeof(sub), "Scan for any C1000");
          break;
      }
      break;
    }

    case UI_DETAIL_RADIO: {
      BLECentralUsage u;
      memset(&u, 0, sizeof(u));
      bool have_u = ble_central_get_usage(&u);
      switch (idx->row) {
        case 0:
          snprintf(title, sizeof(title), "Session State");
          snprintf(sub, sizeof(sub), "%s (%s)", anker_ble_state_str(), anker_ble_status_detail());
          break;
        case 1:
          snprintf(title, sizeof(title), "Cipher & MTU");
          snprintf(sub, sizeof(sub), "%s | MTU %u", anker_ble_cipher_str(),
                   (unsigned)anker_ble_get_mtu());
          break;
        case 2:
          snprintf(title, sizeof(title), "Search Budget");
          snprintf(sub, sizeof(sub), "%lus left", (unsigned long)(ble_central_get_budget() / 1000u));
          break;
        case 3:
          snprintf(title, sizeof(title), "Conn Budget");
          if (have_u) snprintf(sub, sizeof(sub), "%lus app | %lus fast",
                               (unsigned long)u.app_connection_left_s,
                               (unsigned long)u.fast_left_s);
          else snprintf(sub, sizeof(sub), "--");
          break;
        case 4:
          snprintf(title, sizeof(title), "Connections");
          if (have_u) snprintf(sub, sizeof(sub), "%lu conn / %lus total",
                               (unsigned long)u.connections, (unsigned long)u.connected_s);
          else snprintf(sub, sizeof(sub), "--");
          break;
        case 5:
          snprintf(title, sizeof(title), "Poll Interval");
          snprintf(sub, sizeof(sub), "Every %u sec", (unsigned)cr->poll_sec);
          break;
      }
      break;
    }
  }

  menu_cell_basic_draw(ctx, cell, title, sub[0] ? sub : NULL, NULL);
}

static void detail_select(MenuLayer *ml, MenuIndex *idx, void *data) {
  (void)ml;
  detail_win_t *d = (detail_win_t *)data;
  const anker_c1000_state_t *t = anker_ble_telemetry();

  switch (d->kind) {
    case UI_DETAIL_INVERTER:
      if (idx->row == 0) toggle_ac_output();
      else if (idx->row == 3) { anker_ble_send_setter(ANKER_SET_SMART_AC, 1, t->smart_ac_output ? 0 : 1); vibes_short_pulse(); }
      else if (idx->row == 5) { anker_ble_send_setter(ANKER_SET_CAR_OUTPUT, 1, t->car_output_enabled ? 0 : 1); vibes_short_pulse(); }
      else if (idx->row == 7) { anker_ble_send_setter(ANKER_SET_CAR_POWER_SAVING, 1, t->car_power_saving ? 0 : 1); vibes_short_pulse(); }
      break;

    case UI_DETAIL_CHARGING:
      if (idx->row == 3) step_ac_charge_limit();
      else if (idx->row == 4) { anker_ble_send_setter(ANKER_SET_ULTRA_FAST, 1, t->ultra_fast_charging ? 0 : 1); vibes_short_pulse(); }
      break;

    case UI_DETAIL_DISPLAY:
      if (idx->row == 0) { anker_ble_send_setter(ANKER_SET_SCREEN_ENABLED, 1, t->screen_enabled ? 0 : 1); vibes_short_pulse(); }
      else if (idx->row == 1) { anker_ble_send_setter(ANKER_SET_AMBIENT_LIGHT, 1, (t->ambient_light + 1) % 5); vibes_short_pulse(); }
      else if (idx->row == 2) {
        uint8_t cur = (t->lcd_brightness == 0x80) ? 2 : t->lcd_brightness;
        uint8_t next = (cur >= 3 || cur < 1) ? 1 : (uint8_t)(cur + 1);
        anker_ble_send_setter(ANKER_SET_LCD_BRIGHTNESS, 1, next);
        vibes_short_pulse();
      } else if (idx->row == 3) {
        anker_ble_send_setter(ANKER_SET_TEMP_UNIT, 1, t->temp_unit == 1 ? 0 : 1);
        vibes_short_pulse();
      } else if (idx->row == 4) {
        anker_ble_send_setter(ANKER_SET_PORT_MEMORY, 1, t->output_port_memory ? 0 : 1);
        vibes_short_pulse();
      }
      break;

    case UI_DETAIL_SCANNER:
      if (idx->row == 0) {
        if (anker_ble_get_state() == ANKER_BLE_SCANNING) {
          anker_ble_scan_stop();
        } else {
          anker_ble_scan_start(false);
        }
      } else {
        const anker_scan_item_t *it = anker_ble_scan_item((size_t)(idx->row - 1));
        if (it) {
          anker_creds_set_target(it->addr.bytes, it->addr.type);
          anker_ble_connect_addr(&it->addr, it->adv.gcm_hint,
                                 it->adv.model_name[0] ? it->adv.model_name : "SOLIX C1000");
          window_stack_pop(true);
        }
      }
      break;

    case UI_DETAIL_KEYS:
      if (idx->row == 4) {
        int rc = anker_creds_generate_local();
        if (rc == 0) {
          vibes_double_pulse();
          anker_ble_disconnect();
          anker_ble_connect_target();
        } else {
          vibes_long_pulse();
        }
        menu_layer_reload_data(d->ml);
      } else if (idx->row == 5) {
        anker_creds_clear();
        vibes_short_pulse();
        anker_ble_disconnect();
        menu_layer_reload_data(d->ml);
      } else if (idx->row == 6) {
        anker_creds_clear_target();
        vibes_short_pulse();
        menu_layer_reload_data(d->ml);
      }
      break;

    default:
      anker_ble_poll_now();
      break;
  }
}

static void detail_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_detail.ml = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_detail.ml, &s_detail, (MenuLayerCallbacks){
    .get_num_rows = detail_num_rows,
    .get_header_height = detail_header_height,
    .draw_header = detail_draw_header,
    .draw_row = detail_draw_row,
    .select_click = detail_select,
  });
  style_menu(s_detail.ml);
  menu_layer_set_click_config_onto_window(s_detail.ml, w);
  layer_add_child(root, menu_layer_get_layer(s_detail.ml));
}

static void detail_unload(Window *w) {
  if (s_detail.ml) {
    menu_layer_destroy(s_detail.ml);
    s_detail.ml = NULL;
  }
  window_destroy(w);
  s_detail.win = NULL;
}

void ui_menu_push_detail(ui_detail_kind_t kind) {
  if (s_detail.win) {
    window_stack_remove(s_detail.win, false);
  }
  s_detail.kind = kind;
  s_detail.win = window_create();
  window_set_window_handlers(s_detail.win, (WindowHandlers){
    .load = detail_load,
    .unload = detail_unload,
  });
  window_stack_push(s_detail.win, true);
  if (kind == UI_DETAIL_SCANNER && anker_ble_get_state() != ANKER_BLE_SCANNING) {
    anker_ble_scan_start(false);
  }
}

/* ---- Main Sections & Controls Menu ---- */

static uint16_t main_num_sections(MenuLayer *ml, void *ctx) {
  (void)ml; (void)ctx;
  return 3;
}

static uint16_t main_num_rows(MenuLayer *ml, uint16_t section, void *ctx) {
  (void)ml; (void)ctx;
  if (section == 0) return 4; /* Telemetry views */
  if (section == 1) return 6; /* Quick controls */
  return 5;                   /* Radio & keys */
}

static int16_t main_header_height(MenuLayer *ml, uint16_t section, void *ctx) {
  (void)ml; (void)section; (void)ctx;
  return MENU_CELL_BASIC_HEADER_HEIGHT;
}

static void main_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *data) {
  (void)data;
  const char *hdrs[3] = { "Telemetry", "Quick Controls", "Connection & Keys" };
  menu_cell_basic_header_draw(ctx, cell, hdrs[section < 3 ? section : 0]);
}

static void main_draw_row(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  (void)data;
  const anker_c1000_state_t *t = anker_ble_telemetry();
  const anker_creds_t *cr = anker_creds_get();
  char sub[40];
  sub[0] = 0;

  if (idx->section == 0) {
    switch (idx->row) {
      case 0: {
        uint16_t ut = (uint16_t)(t->pd1_output_w + t->pd2_output_w +
                                 t->usb1_output_w + t->usb2_output_w +
                                 t->usb3_output_w + t->usb4_output_w);
        snprintf(sub, sizeof(sub), "C1:%uW C2:%uW Tot:%uW",
                 (unsigned)t->pd1_output_w, (unsigned)t->pd2_output_w, (unsigned)ut);
        menu_cell_basic_draw(ctx, cell, "USB Ports (6)", sub, NULL);
        return;
      }
      case 1:
        snprintf(sub, sizeof(sub), "AC:%s %uW | DC:%s %uW",
                 t->ac_output_enabled ? "ON" : "OFF", (unsigned)t->ac_output_w,
                 t->car_output_enabled ? "ON" : "OFF", (unsigned)t->car1_output_w);
        menu_cell_basic_draw(ctx, cell, "Inverter & Outputs", sub, NULL);
        return;
      case 2:
        snprintf(sub, sizeof(sub), "In:%uW Lim:%uW Sol:%uW",
                 (unsigned)t->total_input_w, (unsigned)t->ac_charge_limit_w,
                 (unsigned)t->solar_input_w);
        menu_cell_basic_draw(ctx, cell, "Charging & Limits", sub, NULL);
        return;
      case 3:
        snprintf(sub, sizeof(sub), "FW %u | Err %u", (unsigned)t->firmware_version,
                 (unsigned)t->device_error_code);
        menu_cell_basic_draw(ctx, cell, "System & Faults", sub, NULL);
        return;
    }
  } else if (idx->section == 1) {
    switch (idx->row) {
      case 0:
        snprintf(sub, sizeof(sub), "%s (%u W)", t->ac_output_enabled ? "ON" : "OFF",
                 (unsigned)t->ac_output_w);
        menu_cell_basic_draw(ctx, cell, "AC Inverter", sub, NULL);
        return;
      case 1:
        snprintf(sub, sizeof(sub), "%s (%u W)", t->car_output_enabled ? "ON" : "OFF",
                 (unsigned)t->car1_output_w);
        menu_cell_basic_draw(ctx, cell, "DC / Car Output", sub, NULL);
        return;
      case 2:
        snprintf(sub, sizeof(sub), "%u W (tap +100W)", (unsigned)t->ac_charge_limit_w);
        menu_cell_basic_draw(ctx, cell, "AC Charge Limit", sub, NULL);
        return;
      case 3:
        snprintf(sub, sizeof(sub), "%s", t->ultra_fast_charging ? "ON" : "OFF");
        menu_cell_basic_draw(ctx, cell, "Ultra-Fast Charge", sub, NULL);
        return;
      case 4:
        snprintf(sub, sizeof(sub), "%s", anker_ambient_str(t->ambient_light));
        menu_cell_basic_draw(ctx, cell, "Ambient Light", sub, NULL);
        return;
      case 5:
        snprintf(sub, sizeof(sub), "Display, SmartAC, Unit");
        menu_cell_basic_draw(ctx, cell, "Display & Power", sub, NULL);
        return;
    }
  } else {
    anker_ble_state_t st = anker_ble_get_state();
    switch (idx->row) {
      case 0:
        if (st == ANKER_BLE_STREAMING) {
          menu_cell_basic_draw(ctx, cell, "Refresh Telemetry", "Poll 0x0040 now", NULL);
        } else {
          menu_cell_basic_draw(ctx, cell, "Connect C1000", anker_ble_status_detail(), NULL);
        }
        return;
      case 1:
        menu_cell_basic_draw(ctx, cell, "Scan Nearby Anker", "Pick station by BLE", NULL);
        return;
      case 2:
        snprintf(sub, sizeof(sub), "%s", anker_key_mode_str(cr->key_mode));
        menu_cell_basic_draw(ctx, cell, "Keys & Pairing", sub, NULL);
        return;
      case 3:
        snprintf(sub, sizeof(sub), "%s | MTU %u", anker_ble_cipher_str(),
                 (unsigned)anker_ble_get_mtu());
        menu_cell_basic_draw(ctx, cell, "BLE Radio Stats", sub, NULL);
        return;
      case 4:
        menu_cell_basic_draw(ctx, cell, "Disconnect", anker_ble_state_str(), NULL);
        return;
    }
  }
}

static void main_select(MenuLayer *ml, MenuIndex *idx, void *data) {
  (void)ml; (void)data;
  const anker_c1000_state_t *t = anker_ble_telemetry();

  if (idx->section == 0) {
    if (idx->row == 0) ui_menu_push_detail(UI_DETAIL_USB);
    else if (idx->row == 1) ui_menu_push_detail(UI_DETAIL_INVERTER);
    else if (idx->row == 2) ui_menu_push_detail(UI_DETAIL_CHARGING);
    else if (idx->row == 3) ui_menu_push_detail(UI_DETAIL_SYSTEM);
  } else if (idx->section == 1) {
    if (idx->row == 0) toggle_ac_output();
    else if (idx->row == 1) { anker_ble_send_setter(ANKER_SET_CAR_OUTPUT, 1, t->car_output_enabled ? 0 : 1); vibes_short_pulse(); }
    else if (idx->row == 2) step_ac_charge_limit();
    else if (idx->row == 3) { anker_ble_send_setter(ANKER_SET_ULTRA_FAST, 1, t->ultra_fast_charging ? 0 : 1); vibes_short_pulse(); }
    else if (idx->row == 4) { anker_ble_send_setter(ANKER_SET_AMBIENT_LIGHT, 1, (t->ambient_light + 1) % 5); vibes_short_pulse(); }
    else if (idx->row == 5) ui_menu_push_detail(UI_DETAIL_DISPLAY);
  } else {
    if (idx->row == 0) {
      if (anker_ble_get_state() == ANKER_BLE_STREAMING) {
        anker_ble_poll_now();
        vibes_short_pulse();
      } else {
        anker_ble_connect_target();
        window_stack_pop(true);
      }
    } else if (idx->row == 1) {
      ui_menu_push_detail(UI_DETAIL_SCANNER);
    } else if (idx->row == 2) {
      ui_menu_push_detail(UI_DETAIL_KEYS);
    } else if (idx->row == 3) {
      ui_menu_push_detail(UI_DETAIL_RADIO);
    } else if (idx->row == 4) {
      anker_ble_disconnect();
      vibes_short_pulse();
    }
  }
}

static void main_load(Window *w) {
  Layer *root = window_get_root_layer(w);
  s_main_ml = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_main_ml, NULL, (MenuLayerCallbacks){
    .get_num_sections = main_num_sections,
    .get_num_rows = main_num_rows,
    .get_header_height = main_header_height,
    .draw_header = main_draw_header,
    .draw_row = main_draw_row,
    .select_click = main_select,
  });
  style_menu(s_main_ml);
  menu_layer_set_click_config_onto_window(s_main_ml, w);
  layer_add_child(root, menu_layer_get_layer(s_main_ml));
}

static void main_unload(Window *w) {
  if (s_main_ml) {
    menu_layer_destroy(s_main_ml);
    s_main_ml = NULL;
  }
  window_destroy(w);
  s_main_win = NULL;
}

void ui_menu_push_main(void) {
  if (s_main_win) return;
  s_main_win = window_create();
  window_set_window_handlers(s_main_win, (WindowHandlers){
    .load = main_load,
    .unload = main_unload,
  });
  window_stack_push(s_main_win, true);
}

void ui_menu_refresh_all(void) {
  if (s_main_ml) {
    menu_layer_reload_data(s_main_ml);
  }
  if (s_detail.ml) {
    menu_layer_reload_data(s_detail.ml);
  }
}
