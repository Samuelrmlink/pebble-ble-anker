#pragma once

#include <stddef.h>
#include <stdint.h>

#define ANKER_SHA256_DIGEST_LEN 32
#define ANKER_SHA256_BLOCK_LEN 64

typedef struct {
  uint32_t h[8];
  uint64_t len;
  uint8_t buf[ANKER_SHA256_BLOCK_LEN];
  size_t buf_len;
} anker_sha256_ctx_t;

void anker_sha256_init(anker_sha256_ctx_t *c);
void anker_sha256_update(anker_sha256_ctx_t *c, const void *data, size_t n);
void anker_sha256_final(anker_sha256_ctx_t *c, uint8_t out[ANKER_SHA256_DIGEST_LEN]);
void anker_sha256(const void *data, size_t n, uint8_t out[ANKER_SHA256_DIGEST_LEN]);
void anker_hmac_sha256(const void *key, size_t keylen,
                       const void *msg, size_t msglen,
                       uint8_t out[ANKER_SHA256_DIGEST_LEN]);
