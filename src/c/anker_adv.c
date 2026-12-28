#include "anker_adv.h"
#include <string.h>

static void hex2(char *d, uint8_t b) {
  static const char H[] = "0123456789ABCDEF";
  d[0] = H[b >> 4];
  d[1] = H[b & 0x0F];
}

static bool eq_ci(const char *a, const char *b) {
  if (!a || !b) {
    return false;
  }
  while (*a && *b) {
    unsigned char ca = (unsigned char)*a++;
    unsigned char cb = (unsigned char)*b++;
    if (ca >= 'a' && ca <= 'z') {
      ca = (unsigned char)(ca - 32);
    }
    if (cb >= 'a' && cb <= 'z') {
      cb = (unsigned char)(cb - 32);
    }
    if (ca != cb) {
      return false;
    }
  }
  return *a == 0 && *b == 0;
}

static const struct {
  char pt[5];
  char code[8];
  const char *name;
  uint8_t is_pps;
} PRODUCT_TABLE[] = {
  { "B105", "A1761", "SOLIX C1000(X)", 1 },
  { "B111", "A1762", "SOLIX C1000 X", 1 },
  { "B118", "A1763", "SOLIX C1000 Gen2", 1 },
  { "B119", "A1765", "SOLIX C1000 Gen2", 1 },
  { "B11E", "AS100", "SOLIX C1000 G2 LE", 1 },
  { "B103", "A1753", "SOLIX C800(P/X)", 1 },
  { "B104", "A1754", "SOLIX C800(P/X)", 1 },
  { "B108", "A1755", "SOLIX C800(P/X)", 1 },
  { "B109", "A1722", "SOLIX C300 AC", 1 },
  { "B10B", "A1723", "SOLIX C300 AC", 1 },
  { "B10E", "A1726", "SOLIX C300 DC", 1 },
  { "B101", "A1781", "SOLIX F2600", 1 },
  { "B102", "A1772", "SOLIX F1500", 1 },
  { "B106", "A1790", "SOLIX F3800", 1 },
  { "B112", "A1790P", "SOLIX F3800 Plus", 1 },
  { "B110", "A1782", "SOLIX F3000", 1 },
  { "B11A", "A1783", "SOLIX C2000 Gen2", 1 },
  { "B11B", "A1785", "SOLIX C2000 Gen2", 1 },
  { "B405", "A2687", "Prime 160W", 0 },
  { "B402", "A2345", "Prime 250W", 0 },
};

bool anker_product_lookup(const char *product_type, char code[8],
                          char name[36], bool *is_pps) {
  if (code) {
    code[0] = 0;
  }
  if (name) {
    name[0] = 0;
  }
  if (is_pps) {
    *is_pps = false;
  }
  if (!product_type || !product_type[0]) {
    return false;
  }
  for (size_t i = 0; i < sizeof(PRODUCT_TABLE) / sizeof(PRODUCT_TABLE[0]); i++) {
    if (eq_ci(PRODUCT_TABLE[i].pt, product_type)) {
      if (code) {
        strncpy(code, PRODUCT_TABLE[i].code, 7);
        code[7] = 0;
      }
      if (name) {
        strncpy(name, PRODUCT_TABLE[i].name, 35);
        name[35] = 0;
      }
      if (is_pps) {
        *is_pps = PRODUCT_TABLE[i].is_pps != 0;
      }
      return true;
    }
  }
  return false;
}

bool anker_adv_parse_raw(const uint8_t *adv_data, size_t adv_len,
                         const uint8_t addr[6], anker_adv_t *out) {
  if (!adv_data || !addr || !out) {
    return false;
  }

  bool has_ff09 = false;
  const uint8_t *mfg = NULL;
  size_t mfg_len = 0;
  const uint8_t *name = NULL;
  size_t name_len = 0;

  size_t i = 0;
  while (i < adv_len) {
    uint8_t elen = adv_data[i];
    if (elen == 0 || i + 1 + elen > adv_len) {
      break;
    }
    uint8_t etype = adv_data[i + 1];
    const uint8_t *eval = adv_data + i + 2;
    size_t vlen = (size_t)(elen - 1);

    if (etype == 0x02 || etype == 0x03) {
      for (size_t k = 0; k + 1 < vlen; k += 2) {
        uint16_t u16 = (uint16_t)(eval[k] | ((uint16_t)eval[k + 1] << 8));
        if (u16 == 0xFF09) {
          has_ff09 = true;
        }
      }
    } else if (etype == 0xFF) {
      mfg = eval;
      mfg_len = vlen;
    } else if (etype == 0x08 || etype == 0x09) {
      name = eval;
      name_len = vlen;
    }
    i += (size_t)elen + 1;
  }

  if (!has_ff09 || !mfg || mfg_len < 12) {
    return false;
  }
  if (mfg[0] != 0xFF || mfg[1] != 0xFF) {
    return false;
  }

  const uint8_t *d = mfg + 2;
  size_t n = mfg_len - 2;
  uint8_t ver = d[0];
  if (ver != 1 && ver != 2) {
    return false;
  }
  if (memcmp(d + 1, addr, 6) != 0) {
    return false;
  }

  memset(out, 0, sizeof(*out));
  out->version = ver;
  memcpy(out->mac, addr, 6);
  out->bound = (d[7] == 2);
  hex2(out->product_type, d[8]);
  hex2(out->product_type + 2, d[9]);
  out->product_type[4] = 0;

  size_t sku_len = (ver == 2) ? 4 : 3;
  if (n >= 10 + sku_len) {
    memcpy(out->sku, d + 10, sku_len);
    out->sku[sku_len] = 0;
  }
  size_t cap_at = 10 + sku_len;
  out->capability = (n > cap_at) ? d[cap_at] : 0;
  out->gcm_hint = (out->capability & 0x04) != 0;

  if (name && name_len) {
    size_t copy_n = name_len < sizeof(out->adv_name) - 1 ? name_len : sizeof(out->adv_name) - 1;
    memcpy(out->adv_name, name, copy_n);
    out->adv_name[copy_n] = 0;
  }

  anker_product_lookup(out->product_type, out->product_code, out->model_name, &out->is_pps);
  return true;
}
