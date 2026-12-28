#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANKER_KEYSTREAM_LEN 67

typedef enum {
  ANKER_MODE_ECDH_LEGACY = 1, /* AES-128-CBC: key = Z[0..15], iv = Z[16..31] */
  ANKER_MODE_GCM = 2,         /* AES-128-GCM: key = Z[0..15], nonce = Z[16..27] */
  ANKER_MODE_ECDH = 3,        /* AES-256-CBC: key/iv from ECIES KDF(Z, 64) */
  ANKER_MODE_ACCOUNT = 4,     /* AES-256-CBC: key = utf8(user_id[:32]), iv = 0 */
} anker_mode_t;

const uint8_t *anker_aad(void);

int anker_kdf(const uint8_t Z[32], uint8_t *out, size_t outlen);
int anker_derive_account_key(const char *account_id, uint8_t key[32], uint8_t iv[16]);
int anker_derive_keys(const uint8_t Z[32], anker_mode_t mode, uint8_t key[32],
                      size_t *keylen, uint8_t iv[16], size_t *ivlen);

int anker_aes_cbc(bool encrypt, const uint8_t *key, size_t keylen,
                  const uint8_t iv[16], const uint8_t *in, size_t n, uint8_t *out,
                  size_t out_cap, size_t *outlen);

int anker_aes_gcm_encrypt(const uint8_t *key, size_t keylen, const uint8_t iv12[12],
                          const uint8_t *aad, size_t aad_len, const uint8_t *pt,
                          size_t n, uint8_t *out, size_t out_cap);

/* Lenient AES-GCM decrypt (CTR from counter block 2, strips trailing 16-byte tag
 * without rejecting mismatched tags, matching bluetooth_rp2_webapp/anker_crypto). */
int anker_aes_gcm_decrypt(const uint8_t *key, size_t keylen, const uint8_t iv12[12],
                          const uint8_t *body, size_t n, uint8_t *out, size_t out_cap);

/* GCM-family negotiation keystream encrypt/decrypt and NAK poison check. */
int anker_neg_encrypt(const uint8_t *pt, size_t n, uint8_t *out, size_t cap);
int anker_neg_decrypt(const uint8_t *body, size_t n, uint8_t *out, size_t cap);
bool anker_nak_poison(const uint8_t *body, size_t n);
