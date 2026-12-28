#include "anker_tlv.h"
#include <string.h>

void anker_le32(uint32_t v, uint8_t out[4]) {
  out[0] = (uint8_t)(v & 0xFF);
  out[1] = (uint8_t)((v >> 8) & 0xFF);
  out[2] = (uint8_t)((v >> 16) & 0xFF);
  out[3] = (uint8_t)((v >> 24) & 0xFF);
}

static bool all_printable(const uint8_t *p, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (p[i] < 0x20 || p[i] > 0x7E) {
      return false;
    }
  }
  return true;
}

static uint32_t le_u32(const uint8_t *p, size_t n) {
  uint32_t v = 0;
  for (size_t i = 0; i < n && i < 4; i++) {
    v |= (uint32_t)p[i] << (8 * i);
  }
  return v;
}

int anker_tlv_next(const uint8_t **p, size_t *left, anker_tlv_item_t *out) {
  if (!p || !*p || !left || !out || *left < 2) {
    return 0;
  }
  const uint8_t *cur = *p;
  uint8_t tag = cur[0];
  uint8_t nn = cur[1];
  if ((size_t)nn + 2 > *left) {
    return 0;
  }

  memset(out, 0, sizeof(*out));
  out->tag = tag;
  out->len = nn;
  out->raw = cur + 2;
  out->raw_len = nn;

  if (nn == 0) {
    out->type_byte = -1;
    out->type = ANKER_TLV_UNKNOWN;
    out->val = cur + 2;
    out->val_len = 0;
  } else {
    uint8_t tb = cur[2];
    const uint8_t *val = cur + 3;
    size_t vlen = (size_t)(nn - 1);
    out->type_byte = tb;
    out->val = val;
    out->val_len = (uint16_t)vlen;

    switch (tb) {
      case 0x00: {
        size_t t = vlen;
        while (t > 0 && val[t - 1] == 0x00) {
          t--;
        }
        out->type = ANKER_TLV_STRING;
        out->val_len = (uint16_t)t;
        break;
      }
      case 0x01:
        out->type = ANKER_TLV_U8;
        out->uval = le_u32(val, vlen);
        break;
      case 0x02:
        out->type = ANKER_TLV_U16;
        out->uval = le_u32(val, vlen);
        break;
      case 0x03:
        out->type = ANKER_TLV_U32;
        out->uval = le_u32(val, vlen);
        break;
      case 0x04:
      case 0x06:
        out->type = ANKER_TLV_BYTES;
        break;
      default:
        out->val = cur + 2;
        out->val_len = nn;
        if (nn >= 2 && all_printable(cur + 2, nn)) {
          out->type = ANKER_TLV_STRING;
        } else {
          out->type = ANKER_TLV_UNKNOWN;
        }
        break;
    }
  }

  *p += (size_t)nn + 2;
  *left -= (size_t)nn + 2;
  return 1;
}

int anker_tlv_neg_next(const uint8_t **p, size_t *left, anker_tlv_item_t *out) {
  if (!p || !*p || !left || !out || *left < 2) {
    return 0;
  }
  const uint8_t *cur = *p;
  uint8_t tag = cur[0];
  uint8_t nn = cur[1];
  if ((size_t)nn + 2 > *left) {
    return 0;
  }

  memset(out, 0, sizeof(*out));
  out->tag = tag;
  out->len = nn;
  out->type_byte = -1;
  out->raw = cur + 2;
  out->raw_len = nn;
  out->val = cur + 2;
  out->val_len = nn;

  if (nn == 1) {
    out->type = ANKER_TLV_U8;
    out->uval = cur[2];
  } else if (nn == 2) {
    out->type = ANKER_TLV_U16;
    out->uval = le_u32(cur + 2, 2);
  } else if (nn == 4) {
    out->type = ANKER_TLV_U32;
    out->uval = le_u32(cur + 2, 4);
  } else if (nn >= 1 && all_printable(cur + 2, nn)) {
    out->type = ANKER_TLV_STRING;
  } else {
    out->type = ANKER_TLV_BYTES;
  }

  *p += (size_t)nn + 2;
  *left -= (size_t)nn + 2;
  return 1;
}

int anker_tlv_put_bare(uint8_t *buf, size_t cap, size_t off,
                       uint8_t tag, const uint8_t *data, size_t len) {
  if (!buf || len > 0xFF || off + 2 + len > cap) {
    return -1;
  }
  buf[off++] = tag;
  buf[off++] = (uint8_t)len;
  if (len && data) {
    memcpy(buf + off, data, len);
    off += len;
  }
  return (int)off;
}

int anker_tlv_put_typed(uint8_t *buf, size_t cap, size_t off,
                        uint8_t tag, uint8_t type_byte, const uint8_t *data, size_t len) {
  if (!buf || len + 1 > 0xFF || off + 3 + len > cap) {
    return -1;
  }
  buf[off++] = tag;
  buf[off++] = (uint8_t)(len + 1);
  buf[off++] = type_byte;
  if (len && data) {
    memcpy(buf + off, data, len);
    off += len;
  }
  return (int)off;
}

int anker_tlv_put_u8(uint8_t *buf, size_t cap, size_t off, uint8_t tag, uint8_t v) {
  return anker_tlv_put_typed(buf, cap, off, tag, 0x01, &v, 1);
}

int anker_tlv_put_u16(uint8_t *buf, size_t cap, size_t off, uint8_t tag, uint16_t v) {
  uint8_t b[2] = { (uint8_t)(v & 0xFF), (uint8_t)(v >> 8) };
  return anker_tlv_put_typed(buf, cap, off, tag, 0x02, b, 2);
}

int anker_tlv_put_u32(uint8_t *buf, size_t cap, size_t off, uint8_t tag, uint32_t v) {
  uint8_t b[4];
  anker_le32(v, b);
  return anker_tlv_put_typed(buf, cap, off, tag, 0x03, b, 4);
}
