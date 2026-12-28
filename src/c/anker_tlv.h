#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
  ANKER_TLV_UNKNOWN = 0,
  ANKER_TLV_STRING,
  ANKER_TLV_U8,
  ANKER_TLV_U16,
  ANKER_TLV_U32,
  ANKER_TLV_BYTES,
} anker_tlv_type_t;

typedef struct {
  uint8_t tag;
  uint8_t len;
  int16_t type_byte;
  anker_tlv_type_t type;
  const uint8_t *raw;
  uint16_t raw_len;
  const uint8_t *val;
  uint16_t val_len;
  uint32_t uval;
} anker_tlv_item_t;

/* Iterate typed telemetry TLVs (tag, len, type_byte, value...). Returns 1 on item, 0 at end. */
int anker_tlv_next(const uint8_t **p, size_t *left, anker_tlv_item_t *out);

/* Iterate bare negotiation TLVs (tag, len, value... without type byte). Returns 1 on item, 0 at end. */
int anker_tlv_neg_next(const uint8_t **p, size_t *left, anker_tlv_item_t *out);

/* Append a bare TLV item: tag, len, data[len]. Returns new offset or -1 on overflow. */
int anker_tlv_put_bare(uint8_t *buf, size_t cap, size_t off,
                       uint8_t tag, const uint8_t *data, size_t len);

/* Append a typed TLV item: tag, len+1, type_byte, data[len]. Returns new offset or -1. */
int anker_tlv_put_typed(uint8_t *buf, size_t cap, size_t off,
                        uint8_t tag, uint8_t type_byte, const uint8_t *data, size_t len);

int anker_tlv_put_u8(uint8_t *buf, size_t cap, size_t off, uint8_t tag, uint8_t v);
int anker_tlv_put_u16(uint8_t *buf, size_t cap, size_t off, uint8_t tag, uint16_t v);
int anker_tlv_put_u32(uint8_t *buf, size_t cap, size_t off, uint8_t tag, uint32_t v);
void anker_le32(uint32_t v, uint8_t out[4]);
