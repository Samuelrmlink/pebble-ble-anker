#include "anker_creds.h"
#include "sdk_compat/wristla_compat.h"
#include <stdio.h>
#include <string.h>

#define PERSIST_KEY_CREDS  0x414E0001u
#define PERSIST_KEY_CONFIG 0x414E0002u
#define CREDS_MAGIC        0x534C5831u /* "SLX1" */

/* Kept under 256 bytes each for Pebble persist_write_data limits. */
typedef struct {
  uint32_t magic;
  uint8_t key_mode;
  uint8_t have_key;
  uint8_t reserved[2];
  uint8_t priv[32];
  uint8_t pub_xy[64];
} persist_creds_blob_t;

typedef struct {
  uint32_t magic;
  char user_id[48];
  uint8_t target_mac[6];
  uint8_t has_target_mac;
  uint8_t target_addr_type;
  uint16_t poll_sec;
  uint8_t auto_connect;
  uint8_t temp_unit_pref;
  int32_t tz_offset_sec;
  char tz_str[32];
} persist_cfg_blob_t;

static anker_creds_t s_creds;

static int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool anker_parse_hex(const char *hex, uint8_t *out, size_t nbytes) {
  if (!hex || !out) {
    return false;
  }
  if (strlen(hex) != nbytes * 2) {
    return false;
  }
  for (size_t i = 0; i < nbytes; i++) {
    int hi = hex_nibble(hex[i * 2]);
    int lo = hex_nibble(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) {
      return false;
    }
    out[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

void anker_to_hex_lower(const uint8_t *in, size_t nbytes, char *out) {
  static const char H[] = "0123456789abcdef";
  for (size_t i = 0; i < nbytes; i++) {
    out[i * 2] = H[in[i] >> 4];
    out[i * 2 + 1] = H[in[i] & 0x0F];
  }
  out[nbytes * 2] = 0;
}

bool anker_parse_mac(const char *str, uint8_t out[6]) {
  if (!str || !out) {
    return false;
  }
  int n = 0;
  while (*str && n < 6) {
    if (*str == ':' || *str == '-' || *str == ' ') {
      str++;
      continue;
    }
    int hi = hex_nibble(*str++);
    int lo = *str ? hex_nibble(*str++) : -1;
    if (hi < 0 || lo < 0) {
      return false;
    }
    out[n++] = (uint8_t)((hi << 4) | lo);
  }
  while (*str == ':' || *str == '-' || *str == ' ') {
    str++;
  }
  return n == 6 && *str == 0;
}

void anker_format_mac(const uint8_t mac[6], char out[18]) {
  snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

static bool nonzero_bytes(const uint8_t *buf, size_t len) {
  for (size_t i = 0; i < len; i++) {
    if (buf[i] != 0) return true;
  }
  return false;
}

static void load_empty_defaults(void) {
  memset(&s_creds, 0, sizeof(s_creds));
  s_creds.key_mode = ANKER_KEY_NONE;
  s_creds.have_key = false;
  s_creds.has_target_mac = false;
  s_creds.target_addr_type = 0;
  s_creds.poll_sec = 5;
  s_creds.tz_offset_sec = 0;
  strncpy(s_creds.tz_str, "UTC0", sizeof(s_creds.tz_str) - 1);
  s_creds.auto_connect = true;
  s_creds.temp_unit_pref = 0;
}

void anker_creds_init(void) {
  load_empty_defaults();

  persist_creds_blob_t cb;
  if (persist_exists(PERSIST_KEY_CREDS) &&
      persist_read_data(PERSIST_KEY_CREDS, &cb, sizeof(cb)) == (int)sizeof(cb) &&
      cb.magic == CREDS_MAGIC) {
    bool nonz = nonzero_bytes(cb.priv, 32) && nonzero_bytes(cb.pub_xy, 64);
    if (nonz) {
      memcpy(s_creds.priv, cb.priv, 32);
      memcpy(s_creds.pub_xy, cb.pub_xy, 64);
      s_creds.have_key = true;
      s_creds.key_mode = (cb.key_mode == ANKER_KEY_LOCAL_GUEST)
                             ? ANKER_KEY_LOCAL_GUEST
                             : ANKER_KEY_IMPORTED;
    }
  }

  persist_cfg_blob_t cfg;
  if (persist_exists(PERSIST_KEY_CONFIG) &&
      persist_read_data(PERSIST_KEY_CONFIG, &cfg, sizeof(cfg)) == (int)sizeof(cfg) &&
      cfg.magic == CREDS_MAGIC) {
    strncpy(s_creds.user_id, cfg.user_id, sizeof(s_creds.user_id) - 1);
    s_creds.user_id[sizeof(s_creds.user_id) - 1] = 0;
    memcpy(s_creds.target_mac, cfg.target_mac, 6);
    s_creds.has_target_mac = cfg.has_target_mac != 0;
    s_creds.target_addr_type = cfg.target_addr_type;
    s_creds.poll_sec = (cfg.poll_sec >= 2 && cfg.poll_sec <= 60) ? cfg.poll_sec : 5;
    s_creds.auto_connect = cfg.auto_connect != 0;
    s_creds.temp_unit_pref = cfg.temp_unit_pref;
    s_creds.tz_offset_sec = cfg.tz_offset_sec;
    if (cfg.tz_str[0]) {
      strncpy(s_creds.tz_str, cfg.tz_str, sizeof(s_creds.tz_str) - 1);
      s_creds.tz_str[sizeof(s_creds.tz_str) - 1] = 0;
    }
  }
}

const anker_creds_t *anker_creds_get(void) {
  return &s_creds;
}

anker_creds_t *anker_creds_mut(void) {
  return &s_creds;
}

bool anker_creds_save(void) {
  persist_creds_blob_t cb;
  memset(&cb, 0, sizeof(cb));
  cb.magic = CREDS_MAGIC;
  cb.key_mode = (uint8_t)s_creds.key_mode;
  cb.have_key = s_creds.have_key ? 1 : 0;
  memcpy(cb.priv, s_creds.priv, 32);
  memcpy(cb.pub_xy, s_creds.pub_xy, 64);

  persist_cfg_blob_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = CREDS_MAGIC;
  strncpy(cfg.user_id, s_creds.user_id, sizeof(cfg.user_id) - 1);
  memcpy(cfg.target_mac, s_creds.target_mac, 6);
  cfg.has_target_mac = s_creds.has_target_mac ? 1 : 0;
  cfg.target_addr_type = s_creds.target_addr_type;
  cfg.poll_sec = s_creds.poll_sec;
  cfg.auto_connect = s_creds.auto_connect ? 1 : 0;
  cfg.temp_unit_pref = s_creds.temp_unit_pref;
  cfg.tz_offset_sec = s_creds.tz_offset_sec;
  strncpy(cfg.tz_str, s_creds.tz_str, sizeof(cfg.tz_str) - 1);

  int r1 = persist_write_data(PERSIST_KEY_CREDS, &cb, sizeof(cb));
  int r2 = persist_write_data(PERSIST_KEY_CONFIG, &cfg, sizeof(cfg));
  return r1 == (int)sizeof(cb) && r2 == (int)sizeof(cfg);
}

void anker_creds_clear(void) {
  memset(s_creds.priv, 0, sizeof(s_creds.priv));
  memset(s_creds.pub_xy, 0, sizeof(s_creds.pub_xy));
  s_creds.have_key = false;
  s_creds.key_mode = ANKER_KEY_NONE;
  s_creds.user_id[0] = 0;
  persist_delete(PERSIST_KEY_CREDS);
  anker_creds_save();
}

int anker_creds_ensure_key(void) {
  if (s_creds.have_key) {
    return 0;
  }
  return anker_creds_generate_local();
}

int anker_creds_generate_local(void) {
  uint8_t priv[32];
  uint8_t pub65[65];
  AppCryptoStatus st = app_crypto_p256_generate(priv, pub65);
  if (st != AppCryptoStatusOk) {
    return (int)st;
  }
  if (pub65[0] != 0x04) {
    return (int)AppCryptoStatusFailed;
  }

  uint8_t rnd[16];
  if (app_crypto_random(rnd, sizeof(rnd)) != AppCryptoStatusOk) {
    uint32_t t = (uint32_t)time(NULL);
    for (int i = 0; i < 16; i++) {
      rnd[i] = (uint8_t)(pub65[1 + i] ^ (t >> ((i & 3) * 8)));
    }
  }
  rnd[6] = (uint8_t)((rnd[6] & 0x0Fu) | 0x40u); /* UUID v4 */
  rnd[8] = (uint8_t)((rnd[8] & 0x3Fu) | 0x80u); /* RFC 4122 variant */

  memcpy(s_creds.priv, priv, 32);
  memcpy(s_creds.pub_xy, pub65 + 1, 64);
  s_creds.have_key = true;
  s_creds.key_mode = ANKER_KEY_LOCAL_GUEST;
  snprintf(s_creds.user_id, sizeof(s_creds.user_id),
           "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
           rnd[0], rnd[1], rnd[2], rnd[3], rnd[4], rnd[5], rnd[6], rnd[7],
           rnd[8], rnd[9], rnd[10], rnd[11], rnd[12], rnd[13], rnd[14], rnd[15]);
  anker_creds_save();
  return 0;
}

bool anker_creds_import_hex(const char *priv_hex, const char *pub_hex,
                            const char *user_id, anker_key_mode_t mode) {
  uint8_t priv[32];
  uint8_t pub_xy[64];
  if (!anker_parse_hex(priv_hex, priv, 32)) {
    return false;
  }
  if (pub_hex && strlen(pub_hex) == 130 && pub_hex[0] == '0' && pub_hex[1] == '4') {
    if (!anker_parse_hex(pub_hex + 2, pub_xy, 64)) {
      return false;
    }
  } else if (!anker_parse_hex(pub_hex, pub_xy, 64)) {
    return false;
  }

  memcpy(s_creds.priv, priv, 32);
  memcpy(s_creds.pub_xy, pub_xy, 64);
  s_creds.have_key = true;
  s_creds.key_mode = (mode == ANKER_KEY_LOCAL_GUEST) ? ANKER_KEY_LOCAL_GUEST : ANKER_KEY_IMPORTED;
  if (user_id && user_id[0]) {
    strncpy(s_creds.user_id, user_id, sizeof(s_creds.user_id) - 1);
    s_creds.user_id[sizeof(s_creds.user_id) - 1] = 0;
  }
  anker_creds_save();
  return true;
}

void anker_creds_set_target(const uint8_t mac[6], uint8_t addr_type) {
  memcpy(s_creds.target_mac, mac, 6);
  s_creds.has_target_mac = true;
  s_creds.target_addr_type = addr_type;
  anker_creds_save();
}

void anker_creds_clear_target(void) {
  memset(s_creds.target_mac, 0, 6);
  s_creds.has_target_mac = false;
  anker_creds_save();
}

void anker_creds_pubkey_fingerprint(char out[12]) {
  if (!s_creds.have_key) {
    snprintf(out, 12, "none");
    return;
  }
  snprintf(out, 12, "%02X%02X:%02X%02X",
           s_creds.pub_xy[0], s_creds.pub_xy[1],
           s_creds.pub_xy[62], s_creds.pub_xy[63]);
}

const char *anker_key_mode_str(anker_key_mode_t mode) {
  switch (mode) {
    case ANKER_KEY_NONE:        return "No Key";
    case ANKER_KEY_IMPORTED:    return "Imported";
    case ANKER_KEY_LOCAL_GUEST: return "Local Guest";
    default:                    return "Unknown";
  }
}
