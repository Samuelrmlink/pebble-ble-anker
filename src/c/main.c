#include <pebble.h>
#include "anker_ble.h"
#include "anker_creds.h"
#include "ui_dashboard.h"
#include "ui_menu.h"
#include <string.h>

static void on_ble_update(void) {
  ui_dashboard_refresh();
  ui_menu_refresh_all();
}

static void send_state_to_phone(const char *status_msg) {
  DictionaryIterator *it = NULL;
  if (app_message_outbox_begin(&it) != APP_MSG_OK || !it) {
    return;
  }
  const anker_creds_t *cr = anker_creds_get();
  char pub_hex[129];
  char mac_str[18];
  if (cr->have_key) {
    anker_to_hex_lower(cr->pub_xy, 64, pub_hex);
  } else {
    pub_hex[0] = 0;
  }
  if (cr->has_target_mac) {
    anker_format_mac(cr->target_mac, mac_str);
  } else {
    mac_str[0] = 0;
  }

  dict_write_cstring(it, MESSAGE_KEY_CMD, "state");
  dict_write_cstring(it, MESSAGE_KEY_PUB_HEX, pub_hex);
  dict_write_cstring(it, MESSAGE_KEY_USER_ID, cr->user_id);
  dict_write_cstring(it, MESSAGE_KEY_TARGET_MAC, mac_str);
  dict_write_uint16(it, MESSAGE_KEY_POLL_SEC, cr->poll_sec);
  dict_write_int32(it, MESSAGE_KEY_TZ_OFFSET, cr->tz_offset_sec);
  dict_write_uint8(it, MESSAGE_KEY_KEY_MODE, (uint8_t)cr->key_mode);
  dict_write_uint8(it, MESSAGE_KEY_AUTO_CONNECT, cr->auto_connect ? 1 : 0);
  dict_write_uint8(it, MESSAGE_KEY_TEMP_UNIT, cr->temp_unit_pref);
  if (status_msg && status_msg[0]) {
    dict_write_cstring(it, MESSAGE_KEY_ACK_STATUS, status_msg);
  }
  app_message_outbox_send();
}

static void prv_inbox_received(DictionaryIterator *iter, void *context) {
  (void)context;
  Tuple *t_cmd = dict_find(iter, MESSAGE_KEY_CMD);
  const char *cmd = (t_cmd && t_cmd->type == TUPLE_CSTRING) ? t_cmd->value->cstring : "config";

  if (strcmp(cmd, "req_state") == 0) {
    send_state_to_phone("ok");
    return;
  }

  bool reconnect = false;
  anker_creds_t *cr = anker_creds_mut();

  if (strcmp(cmd, "clear_keys") == 0) {
    anker_creds_clear();
    vibes_short_pulse();
    send_state_to_phone("cleared");
    on_ble_update();
    anker_ble_disconnect();
    return;
  }

  if (strcmp(cmd, "keygen_watch") == 0) {
    int rc = anker_creds_generate_local();
    if (rc == 0) {
      vibes_double_pulse();
      send_state_to_phone("keygen_ok");
      on_ble_update();
      anker_ble_disconnect();
      anker_ble_connect_target();
    } else {
      send_state_to_phone("keygen_err");
    }
    return;
  }

  /* Apply configuration & optional imported/generated keypair from phone settings */

  Tuple *t_priv = dict_find(iter, MESSAGE_KEY_PRIV_HEX);
  Tuple *t_pub  = dict_find(iter, MESSAGE_KEY_PUB_HEX);
  Tuple *t_uid  = dict_find(iter, MESSAGE_KEY_USER_ID);
  Tuple *t_mode = dict_find(iter, MESSAGE_KEY_KEY_MODE);

  const char *priv_s = (t_priv && t_priv->type == TUPLE_CSTRING) ? t_priv->value->cstring : NULL;
  const char *pub_s  = (t_pub  && t_pub->type  == TUPLE_CSTRING) ? t_pub->value->cstring  : NULL;
  const char *uid_s  = (t_uid  && t_uid->type  == TUPLE_CSTRING) ? t_uid->value->cstring  : NULL;

  if (priv_s && *priv_s && pub_s && *pub_s) {
    anker_key_mode_t mode = ANKER_KEY_IMPORTED;
    if (t_mode) {
      uint8_t mv = (uint8_t)t_mode->value->int32;
      if (mv <= ANKER_KEY_LOCAL_GUEST) {
        mode = (anker_key_mode_t)mv;
      }
    }
    if (anker_creds_import_hex(priv_s, pub_s, uid_s, mode)) {
      reconnect = true;
    }
  } else if (uid_s && *uid_s) {
    if (strcmp(cr->user_id, uid_s) != 0) {
      strncpy(cr->user_id, uid_s, sizeof(cr->user_id) - 1);
      cr->user_id[sizeof(cr->user_id) - 1] = 0;
      reconnect = true;
    }
  }

  Tuple *t_mac = dict_find(iter, MESSAGE_KEY_TARGET_MAC);
  if (t_mac && t_mac->type == TUPLE_CSTRING) {
    const char *ms = t_mac->value->cstring;
    uint8_t parsed[6];
    if (!ms[0]) {
      cr->has_target_mac = false;
      memset(cr->target_mac, 0, 6);
    } else if (anker_parse_mac(ms, parsed)) {
      if (!cr->has_target_mac || memcmp(cr->target_mac, parsed, 6) != 0) {
        memcpy(cr->target_mac, parsed, 6);
        cr->has_target_mac = true;
        cr->target_addr_type = 0;
        reconnect = true;
      }
    }
  }

  Tuple *t_poll = dict_find(iter, MESSAGE_KEY_POLL_SEC);
  if (t_poll) {
    int32_t ps = t_poll->value->int32;
    if (ps >= 2 && ps <= 60) {
      cr->poll_sec = (uint16_t)ps;
    }
  }

  Tuple *t_tz = dict_find(iter, MESSAGE_KEY_TZ_OFFSET);
  if (t_tz) {
    cr->tz_offset_sec = t_tz->value->int32;
  }

  Tuple *t_auto = dict_find(iter, MESSAGE_KEY_AUTO_CONNECT);
  if (t_auto) {
    cr->auto_connect = (t_auto->value->int32 != 0);
  }

  Tuple *t_tu = dict_find(iter, MESSAGE_KEY_TEMP_UNIT);
  if (t_tu) {
    int32_t u = t_tu->value->int32;
    if (u >= 0 && u <= 2) {
      cr->temp_unit_pref = (uint8_t)u;
    }
  }

  anker_creds_save();
  vibes_short_pulse();
  send_state_to_phone("saved");
  on_ble_update();

  if (reconnect && cr->auto_connect) {
    anker_ble_disconnect();
    anker_ble_connect_target();
  }
}

static void init(void) {
  anker_creds_init();
  anker_ble_init(on_ble_update);

  app_message_register_inbox_received(prv_inbox_received);
  app_message_open(512, 384);

  Window *dash = ui_dashboard_create();
  window_stack_push(dash, true);

  if (anker_creds_get()->auto_connect) {
    anker_ble_connect_target();
  }
}

static void deinit(void) {
  anker_ble_deinit();
  ui_dashboard_destroy();
}

int main(void) {
  init();
  app_event_loop();
  deinit();
  return 0;
}
