#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint8_t version;
  uint8_t mac[6];
  bool bound;
  char product_type[5];
  char sku[5];
  uint8_t capability;
  bool gcm_hint;
  char product_code[8];
  char model_name[36];
  char adv_name[24];
  bool is_pps;
} anker_adv_t;

/* Parse raw BLE advertising payload (up to 31 bytes) for Anker Solix / Power devices. */
bool anker_adv_parse_raw(const uint8_t *adv_data, size_t adv_len,
                         const uint8_t addr[6], anker_adv_t *out);

bool anker_product_lookup(const char *product_type, char code[8],
                          char name[36], bool *is_pps);
