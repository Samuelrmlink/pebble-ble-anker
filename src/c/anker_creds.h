#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
  ANKER_KEY_NONE        = 0,
  ANKER_KEY_IMPORTED    = 1,
  ANKER_KEY_LOCAL_GUEST = 2,
} anker_key_mode_t;

typedef struct {
  uint8_t priv[32];
  uint8_t pub_xy[64];
  bool have_key;
  anker_key_mode_t key_mode;

  char user_id[48];
  uint8_t target_mac[6];
  bool has_target_mac;
  uint8_t target_addr_type; /* 0=Public, 1=Random */

  uint16_t poll_sec;
  int32_t tz_offset_sec;
  char tz_str[32];
  bool auto_connect;
  uint8_t temp_unit_pref; /* 0=Device, 1=C, 2=F */
} anker_creds_t;

void anker_creds_init(void);
const anker_creds_t *anker_creds_get(void);
anker_creds_t *anker_creds_mut(void);
bool anker_creds_save(void);

/* Clear stored credentials and user_id (a fresh local key will be generated on next connect
 * unless credentials are imported via Pebble app settings). */
void anker_creds_clear(void);

/* Ensure a valid P-256 keypair exists; if none is stored yet, generates a local guest keypair.
 * Returns 0 on success, or AppCryptoStatus error. */
int anker_creds_ensure_key(void);

/* Generate a fresh P-256 keypair + UUIDv4 guest user_id using watch hardware RNG
 * (app_crypto_p256_generate + app_crypto_random). Returns 0 on success, or AppCryptoStatus error. */
int anker_creds_generate_local(void);

/* Import hex private key (64 chars), hex uncompressed X||Y public key (128 chars),
 * and user_id string. Returns true on success. */
bool anker_creds_import_hex(const char *priv_hex, const char *pub_hex,
                            const char *user_id, anker_key_mode_t mode);

void anker_creds_set_target(const uint8_t mac[6], uint8_t addr_type);
void anker_creds_clear_target(void);

/* Utilities */
bool anker_parse_hex(const char *hex, uint8_t *out, size_t nbytes);
void anker_to_hex_lower(const uint8_t *in, size_t nbytes, char *out);
bool anker_parse_mac(const char *str, uint8_t out[6]);
void anker_format_mac(const uint8_t mac[6], char out[18]);
void anker_creds_pubkey_fingerprint(char out[12]);
const char *anker_key_mode_str(anker_key_mode_t mode);
