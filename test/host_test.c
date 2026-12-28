#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "anker_adv.h"
#include "anker_c1000.h"
#include "anker_frame.h"
#include "anker_tlv.h"
#include "crypto/anker_crypto.h"

static void test_frame_and_reasm(void) {
  uint8_t payload[] = { 0xA1, 0x01, 0x21, 0xFE, 0x05, 0x03, 0x10, 0x20, 0x30, 0x40 };
  uint8_t wire[64];
  int fl = anker_frame_build(0x0F, 0x0040, true, 0, payload, sizeof(payload), wire, sizeof(wire));
  assert(fl == (int)(sizeof(payload) + ANKER_FRAME_OVERHEAD));

  anker_frame_t f;
  assert(anker_frame_parse(wire, (size_t)fl, &f));
  assert(f.length_ok);
  assert(f.checksum_ok);
  assert(f.encrypted);
  assert(!f.fragmented);
  assert(f.function_type == 0x0F);
  assert(f.opcode == 0x0040);
  assert(f.payload_len == sizeof(payload));
  assert(memcmp(f.payload, payload, sizeof(payload)) == 0);

  /* Fragmented 2-part response reassembly */
  uint8_t frag1[32], frag2[32];
  uint8_t p1[] = { 0x12, 0x00, 0xAA, 0xBB };
  uint8_t p2[] = { 0x22, 0xCC, 0xDD };
  int l1 = anker_frame_build(0x0F, 0x0840, false, 0, p1, sizeof(p1), frag1, sizeof(frag1));
  int l2 = anker_frame_build(0x0F, 0x0840, false, 0, p2, sizeof(p2), frag2, sizeof(frag2));
  assert(l1 > 0 && l2 > 0);
  /* Set fragment bit and recompute xor checksum */
  frag1[7] |= ANKER_FEAT_FRAGMENT;
  uint8_t c1 = 0;
  for (int i = 0; i < l1 - 1; i++) c1 ^= frag1[i];
  frag1[l1 - 1] = c1;

  frag2[7] |= ANKER_FEAT_FRAGMENT;
  uint8_t c2 = 0;
  for (int i = 0; i < l2 - 1; i++) c2 ^= frag2[i];
  frag2[l2 - 1] = c2;

  anker_reasm_t r;
  anker_reasm_reset(&r);
  anker_frame_t f1, f2;
  assert(anker_frame_parse(frag1, (size_t)l1, &f1) && f1.checksum_ok && f1.fragmented);
  assert(anker_frame_parse(frag2, (size_t)l2, &f2) && f2.checksum_ok && f2.fragmented);
  const uint8_t *out = NULL;
  assert(anker_reasm_push(&r, &f1, &out) == 0);
  int rn = anker_reasm_push(&r, &f2, &out);
  assert(rn == 5);
  uint8_t expect[5] = { 0x00, 0xAA, 0xBB, 0xCC, 0xDD };
  assert(memcmp(out, expect, 5) == 0);
}

static void test_crypto_roundtrip(void) {
  uint8_t Z[32];
  for (int i = 0; i < 32; i++) Z[i] = (uint8_t)(i + 1);

  /* ECIES KDF + AES-256-CBC roundtrip */
  uint8_t key[32], iv[16];
  size_t kl = 0, ivl = 0;
  assert(anker_derive_keys(Z, ANKER_MODE_ECDH, key, &kl, iv, &ivl) == 0);
  assert(kl == 32 && ivl == 16);

  const uint8_t msg[] = "SOLIX C1000 telemetry check!";
  uint8_t ct[64], dec[64];
  size_t ct_len = 0, dec_len = 0;
  assert(anker_aes_cbc(true, key, kl, iv, msg, sizeof(msg), ct, sizeof(ct), &ct_len) == 0);
  assert(ct_len == 32);
  assert(anker_aes_cbc(false, key, kl, iv, ct, ct_len, dec, sizeof(dec), &dec_len) == 0);
  assert(dec_len == sizeof(msg));
  assert(memcmp(dec, msg, sizeof(msg)) == 0);

  /* AES-128-GCM encrypt + lenient decrypt roundtrip */
  assert(anker_derive_keys(Z, ANKER_MODE_GCM, key, &kl, iv, &ivl) == 0);
  assert(kl == 16 && ivl == 12);
  int gcl = anker_aes_gcm_encrypt(key, kl, iv, anker_aad(), 16, msg, sizeof(msg), ct, sizeof(ct));
  assert(gcl == (int)(sizeof(msg) + 16));
  int gdl = anker_aes_gcm_decrypt(key, kl, iv, ct, (size_t)gcl, dec, sizeof(dec));
  assert(gdl == (int)sizeof(msg));
  assert(memcmp(dec, msg, sizeof(msg)) == 0);

  /* Negotiation keystream encrypt/decrypt */
  int ncl = anker_neg_encrypt(msg, sizeof(msg), ct, sizeof(ct));
  assert(ncl == (int)(sizeof(msg) + 16));
  int ndl = anker_neg_decrypt(ct, (size_t)ncl, dec, sizeof(dec));
  assert(ndl == (int)sizeof(msg));
  assert(memcmp(dec, msg, sizeof(msg)) == 0);
}

static void test_adv_parser(void) {
  const uint8_t mac[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
  /* AD: 16-bit UUID 0xFF09 + Mfg 0xFFFF v2 mac bound=2 PT=B105 SKU="5YX " cap=0x04 */
  const uint8_t adv_raw[] = {
    0x03, 0x03, 0x09, 0xFF,
    0x12, 0xFF, 0xFF, 0xFF,
    0x02,
    0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
    0x02,
    0xB1, 0x05,
    '5', 'Y', 'X', ' ',
    0x04
  };
  anker_adv_t out;
  assert(anker_adv_parse_raw(adv_raw, sizeof(adv_raw), mac, &out));
  assert(strcmp(out.product_type, "B105") == 0);
  assert(strcmp(out.product_code, "A1761") == 0);
  assert(out.is_pps);
  assert(out.bound);
  assert(out.gcm_hint);
}

static void test_c1000_telemetry_and_setters(void) {
  uint8_t buf[256];
  int off = 0;
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xA4, 145);  /* 14.5h */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xA5, 650);  /* AC in 650W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xA6, 120);  /* AC out 120W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xA7, 65);   /* PD1 65W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xA8, 20);   /* PD2 20W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xA9, 10);   /* USB1 10W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xAD, 35);   /* Car 35W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xAE, 150);  /* Solar 150W */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xAF, 800);  /* Total in */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xB0, 250);  /* Total out */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xBC, 2);     /* AC source */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xBD, 24);    /* 24C */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xBF, 2);     /* Charging */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xC1, 82);    /* 82% */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xC6, 1);     /* PD1 active */
  off = anker_tlv_put_u16(buf, sizeof(buf), (size_t)off, 0xD1, 1000); /* AC limit 1000W */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xD7, 1);     /* AC enabled */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xD8, 1);     /* Car enabled */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xDA, 60);    /* 60Hz */
  off = anker_tlv_put_u8(buf, sizeof(buf), (size_t)off, 0xE5, 1);     /* Ultra-fast */
  off = anker_tlv_put_u32(buf, sizeof(buf), (size_t)off, 0xF7, 1);    /* Port memory */
  uint8_t cap[2] = { 2, 2 };
  off = anker_tlv_put_typed(buf, sizeof(buf), (size_t)off, 0xF8, 0x04, cap, 2);
  assert(off > 0);

  anker_c1000_state_t st;
  memset(&st, 0, sizeof(st));
  int n = anker_c1000_decode_telemetry(buf, (size_t)off, 0x0840, 1700000100u, &st);
  assert(n == 22);
  assert(st.valid && st.have_settings);
  assert(st.battery_pct == 82);
  assert(st.remaining_tenths_h == 145);
  assert(st.ac_input_w == 650 && st.solar_input_w == 150 && st.total_input_w == 800);
  assert(st.ac_output_w == 120 && st.pd1_output_w == 65 && st.pd2_output_w == 20);
  assert(st.usb1_output_w == 10 && st.car1_output_w == 35 && st.total_output_w == 250);
  assert(st.ac_charge_limit_w == 1000 && st.ac_output_enabled && st.car_output_enabled);
  assert(st.ac_frequency_hz == 60 && st.ultra_fast_charging);
  assert(st.output_port_memory && st.car_power_saving && st.smart_ac_output);

  /* Verify incremental 0x0402 preserves settings like ac_charge_limit_w */
  uint8_t live[32];
  int loff = anker_tlv_put_u16(live, sizeof(live), 0, 0xBB, 0); /* AC off live mirror */
  loff = anker_tlv_put_u16(live, sizeof(live), (size_t)loff, 0xA6, 0);
  assert(anker_c1000_decode_telemetry(live, (size_t)loff, 0x0402, 1700000102u, &st) == 2);
  assert(!st.ac_output_enabled && st.ac_output_w == 0);
  assert(st.ac_charge_limit_w == 1000);

  /* Setter payload check */
  uint8_t sp[32];
  int sl = anker_c1000_build_setter(2, 700, 1700000000u, sp, sizeof(sp));
  assert(sl == 3 + 5 + 7);
  assert(sp[0] == 0xA1 && sp[2] == 0x21);
  assert(sp[3] == 0xA2 && sp[5] == 0x02 && sp[6] == (700 & 0xFF) && sp[7] == (700 >> 8));
  assert(sp[8] == 0xFE && sp[10] == 0x03);
}

int main(void) {
  test_frame_and_reasm();
  test_crypto_roundtrip();
  test_adv_parser();
  test_c1000_telemetry_and_setters();
  printf("ALL HOST TESTS PASSED!\n");
  return 0;
}
