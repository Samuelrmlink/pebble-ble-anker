#pragma once

#include <stddef.h>
#include <stdint.h>

void gf128_mul(const uint8_t x[16], const uint8_t y[16], uint8_t z[16]);
void ghash_aad_ct(const uint8_t H[16], const uint8_t *aad, size_t aad_len,
                  const uint8_t *ct, size_t ct_len, uint8_t out[16]);
