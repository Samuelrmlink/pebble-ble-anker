#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANKER_FRAME_OVERHEAD 10
#define ANKER_FEAT_FRAGMENT  0x80
#define ANKER_FEAT_ENCRYPTED 0x40
#define ANKER_OPCODE_HI_MASK 0x0F
#define ANKER_RESPONSE_HI_BIT 0x08
#define ANKER_REASM_MAX      640

typedef struct {
  uint8_t version;
  uint8_t slave_id;
  uint8_t function_type;
  uint8_t feature_byte;
  bool fragmented;
  bool encrypted;
  uint8_t opcode_hi;
  uint8_t opcode_lo;
  uint16_t opcode;
  bool is_response;
  bool length_ok;
  bool checksum_ok;
  uint8_t frag_index;
  uint8_t frag_count;
  const uint8_t *payload;
  uint16_t payload_len;
} anker_frame_t;

typedef struct {
  uint16_t opcode;
  uint8_t expect_count;
  uint8_t have_mask;
  uint16_t len;
  uint8_t buf[ANKER_REASM_MAX];
} anker_reasm_t;

bool anker_frame_parse(const uint8_t *buf, size_t len, anker_frame_t *out);
int anker_frame_build(uint8_t function_type, uint16_t opcode, bool encrypted,
                      uint8_t slave_id, const uint8_t *payload, size_t n,
                      uint8_t *out, size_t cap);

void anker_reasm_reset(anker_reasm_t *r);
int anker_reasm_push(anker_reasm_t *r, const anker_frame_t *f, const uint8_t **out);
