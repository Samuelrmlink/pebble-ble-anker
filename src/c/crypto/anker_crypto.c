#include "anker_crypto.h"
#include "aes.h"
#include "ghash.h"
#include "sha256.h"
#include <string.h>

static const uint8_t KEYSTREAM[ANKER_KEYSTREAM_LEN] = {
  0xab, 0x86, 0x3f, 0xd2, 0xe6, 0x3a, 0x29, 0xb2, 0xfe, 0xb4, 0x08, 0xc9, 0x4b, 0x6f, 0x66, 0xd5,
  0x83, 0x79, 0x83, 0xd0, 0x3a, 0xe4, 0xc0, 0x82, 0xf6, 0xef, 0xe0, 0x56, 0x34, 0x51, 0xfb, 0x3e,
  0xd0, 0x9a, 0xcc, 0x47, 0x7e, 0x96, 0xb3, 0x3f, 0xb9, 0x6c, 0x16, 0x09, 0xab, 0xdd, 0xcb, 0x5c,
  0x53, 0x51, 0x2e, 0x51, 0x08, 0x94, 0x4f, 0x9e, 0xab, 0x52, 0x97, 0x5c, 0xed, 0x6d, 0x8c, 0x49,
  0x0c, 0x73, 0x6e
};

static const uint8_t GHASH_H[16] = {
  0xc8, 0xad, 0xd2, 0xd2, 0xfc, 0x09, 0x9e, 0xe3, 0xff, 0x84, 0x8b, 0x0f, 0xc8, 0xcd, 0xc7, 0x38
};

static const uint8_t EJ0[16] = {
  0xbe, 0xfd, 0xec, 0xb8, 0xa8, 0x64, 0x65, 0x30, 0x40, 0xb7, 0x4b, 0xc0, 0x94, 0x1c, 0xac, 0xa2
};

static const uint8_t AAD[16] = {
  0x33, 0x22, 0x11, 0x00, 0x77, 0x66, 0x55, 0x44, 0xbb, 0xaa, 0x99, 0x88, 0xff, 0xee, 0xdd, 0xcc
};

static const uint8_t POISON_A[4] = { 0xb0, 0x73, 0x3c, 0xc3 };
static const uint8_t POISON_B[4] = { 0x4c, 0x4d, 0x80, 0x7e };

const uint8_t *anker_aad(void) {
  return AAD;
}

int anker_kdf(const uint8_t Z[32], uint8_t *out, size_t outlen) {
  static const char INFO[] = "ECIES";
  const size_t info_len = sizeof(INFO) - 1;
  if (!Z || !out || outlen == 0) {
    return -1;
  }

  uint8_t h[ANKER_SHA256_DIGEST_LEN];
  anker_hmac_sha256(Z, 32, INFO, info_len, h);

  size_t done = 0;
  while (done < outlen) {
    uint8_t msg[ANKER_SHA256_DIGEST_LEN + 8];
    memcpy(msg, h, ANKER_SHA256_DIGEST_LEN);
    memcpy(msg + ANKER_SHA256_DIGEST_LEN, INFO, info_len);

    uint8_t blk[ANKER_SHA256_DIGEST_LEN];
    anker_hmac_sha256(Z, 32, msg, ANKER_SHA256_DIGEST_LEN + info_len, blk);

    size_t take = outlen - done;
    if (take > ANKER_SHA256_DIGEST_LEN) {
      take = ANKER_SHA256_DIGEST_LEN;
    }
    memcpy(out + done, blk, take);
    done += take;

    if (done < outlen) {
      uint8_t next[ANKER_SHA256_DIGEST_LEN];
      anker_hmac_sha256(Z, 32, h, ANKER_SHA256_DIGEST_LEN, next);
      memcpy(h, next, ANKER_SHA256_DIGEST_LEN);
    }
  }
  return 0;
}

int anker_derive_account_key(const char *account_id, uint8_t key[32], uint8_t iv[16]) {
  if (!key || !iv) {
    return -1;
  }
  memset(key, 0, 32);
  memset(iv, 0, 16);
  if (!account_id) {
    return 0;
  }
  size_t n = strlen(account_id);
  if (n > 32) {
    n = 32;
  }
  memcpy(key, account_id, n);
  return 0;
}

int anker_derive_keys(const uint8_t Z[32], anker_mode_t mode, uint8_t key[32],
                      size_t *keylen, uint8_t iv[16], size_t *ivlen) {
  if (!Z || !key || !keylen || !iv || !ivlen) {
    return -1;
  }
  switch (mode) {
    case ANKER_MODE_ECDH_LEGACY:
      memcpy(key, Z, 16);
      *keylen = 16;
      memcpy(iv, Z + 16, 16);
      *ivlen = 16;
      return 0;
    case ANKER_MODE_GCM:
      memcpy(key, Z, 16);
      *keylen = 16;
      memset(iv, 0, 16);
      memcpy(iv, Z + 16, 12);
      *ivlen = 12;
      return 0;
    case ANKER_MODE_ECDH: {
      uint8_t kdf[64];
      if (anker_kdf(Z, kdf, sizeof kdf) != 0) {
        return -1;
      }
      memcpy(key, kdf, 32);
      *keylen = 32;
      memcpy(iv, kdf + 32, 16);
      *ivlen = 16;
      return 0;
    }
    default:
      return -1;
  }
}

int anker_aes_cbc(bool encrypt, const uint8_t *key, size_t keylen,
                  const uint8_t iv[16], const uint8_t *in, size_t n, uint8_t *out,
                  size_t out_cap, size_t *outlen) {
  if (!key || !iv || !out || !outlen) {
    return -1;
  }
  if (n && !in) {
    return -1;
  }
  if (keylen != 16 && keylen != 24 && keylen != 32) {
    return -1;
  }

  struct AES_ctx ctx;
  AES_init_ctx_iv(&ctx, key, keylen, iv);

  if (encrypt) {
    size_t pad = 16 - (n % 16);
    size_t total = n + pad;
    if (total > out_cap) {
      return -1;
    }
    if (n) {
      memcpy(out, in, n);
    }
    memset(out + n, (int)pad, pad);
    AES_CBC_encrypt_buffer(&ctx, out, total);
    *outlen = total;
    return 0;
  }

  if (n % 16 || n == 0 || n > out_cap) {
    return -1;
  }
  memcpy(out, in, n);
  AES_CBC_decrypt_buffer(&ctx, out, n);

  uint8_t pad = out[n - 1];
  bool ok = pad >= 1 && pad <= 16 && (size_t)pad <= n;
  if (ok) {
    for (size_t i = 0; i < pad; i++) {
      if (out[n - 1 - i] != pad) {
        ok = false;
        break;
      }
    }
  }
  *outlen = ok ? n - pad : n;
  return 0;
}

static void ctr_inc(uint8_t blk[16]) {
  for (int i = 15; i >= 12; i--) {
    if (++blk[i] != 0) {
      break;
    }
  }
}

static void ctr_xor(const struct AES_ctx *ctx, uint8_t ctr[16], uint8_t *buf, size_t len) {
  size_t off = 0;
  while (off < len) {
    uint8_t ks[16];
    memcpy(ks, ctr, 16);
    AES_ECB_encrypt(ctx, ks);
    size_t n = len - off;
    if (n > 16) {
      n = 16;
    }
    for (size_t i = 0; i < n; i++) {
      buf[off + i] ^= ks[i];
    }
    ctr_inc(ctr);
    off += n;
  }
}

static void gcm_setup(const struct AES_ctx *ctx, const uint8_t iv12[12],
                      uint8_t H[16], uint8_t ej0[16], uint8_t ctr1[16]) {
  memset(H, 0, 16);
  AES_ECB_encrypt(ctx, H);

  uint8_t j0[16];
  memcpy(j0, iv12, 12);
  j0[12] = 0;
  j0[13] = 0;
  j0[14] = 0;
  j0[15] = 1;

  memcpy(ej0, j0, 16);
  AES_ECB_encrypt(ctx, ej0);

  memcpy(ctr1, j0, 16);
  ctr_inc(ctr1);
}

int anker_aes_gcm_encrypt(const uint8_t *key, size_t keylen, const uint8_t iv12[12],
                          const uint8_t *aad, size_t aad_len, const uint8_t *pt,
                          size_t n, uint8_t *out, size_t out_cap) {
  if (!key || !iv12 || !out) {
    return -1;
  }
  if (n && !pt) {
    return -1;
  }
  if (keylen != 16 && keylen != 24 && keylen != 32) {
    return -1;
  }
  if (n + 16 > out_cap) {
    return -1;
  }

  struct AES_ctx ctx;
  AES_init_ctx(&ctx, key, keylen);
  uint8_t H[16], ej0[16], ctr[16];
  gcm_setup(&ctx, iv12, H, ej0, ctr);

  if (n) {
    memcpy(out, pt, n);
  }
  ctr_xor(&ctx, ctr, out, n);

  uint8_t s[16];
  ghash_aad_ct(H, aad, aad_len, out, n, s);
  for (int i = 0; i < 16; i++) {
    out[n + i] = (uint8_t)(s[i] ^ ej0[i]);
  }
  return (int)(n + 16);
}

int anker_aes_gcm_decrypt(const uint8_t *key, size_t keylen, const uint8_t iv12[12],
                          const uint8_t *body, size_t n, uint8_t *out, size_t out_cap) {
  if (!key || !iv12 || !body || !out) {
    return -1;
  }
  if (keylen != 16 && keylen != 24 && keylen != 32) {
    return -1;
  }

  size_t pt_len = n >= 16 ? n - 16 : n;
  if (pt_len > out_cap) {
    return -1;
  }

  struct AES_ctx ctx;
  AES_init_ctx(&ctx, key, keylen);
  uint8_t H[16], ej0[16], ctr[16];
  gcm_setup(&ctx, iv12, H, ej0, ctr);
  (void)H;
  (void)ej0;

  if (pt_len) {
    memcpy(out, body, pt_len);
  }
  ctr_xor(&ctx, ctr, out, pt_len);
  return (int)pt_len;
}

static void xor_n(uint8_t *d, const uint8_t *a, const uint8_t *b, size_t n) {
  for (size_t i = 0; i < n; i++) {
    d[i] = (uint8_t)(a[i] ^ b[i]);
  }
}

int anker_neg_encrypt(const uint8_t *pt, size_t n, uint8_t *out, size_t cap) {
  if (!pt || !out || n > ANKER_KEYSTREAM_LEN || cap < n + 16) {
    return -1;
  }
  xor_n(out, pt, KEYSTREAM, n);
  uint8_t tag[16];
  ghash_aad_ct(GHASH_H, AAD, 16, out, n, tag);
  xor_n(out + n, tag, EJ0, 16);
  return (int)(n + 16);
}

int anker_neg_decrypt(const uint8_t *body, size_t n, uint8_t *out, size_t cap) {
  if (!body || !out) {
    return -1;
  }
  size_t keep = n >= 16 ? n - 16 : n;
  if (cap < keep) {
    return -1;
  }
  size_t m = keep < ANKER_KEYSTREAM_LEN ? keep : ANKER_KEYSTREAM_LEN;
  xor_n(out, body, KEYSTREAM, m);
  if (keep > m) {
    memcpy(out + m, body + m, keep - m);
  }
  return (int)keep;
}

bool anker_nak_poison(const uint8_t *body, size_t n) {
  if (!body || n < 4) {
    return false;
  }
  return memcmp(body, POISON_A, 4) == 0 || memcmp(body, POISON_B, 4) == 0;
}
