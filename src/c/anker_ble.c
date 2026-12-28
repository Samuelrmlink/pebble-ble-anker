#include "anker_ble.h"
#include "anker_creds.h"
#include "anker_frame.h"
#include "anker_tlv.h"
#include "crypto/anker_crypto.h"
#include <stdio.h>
#include <string.h>

#define FT_ZX 0x01
#define FT_CH 0x0F

#define SCAN_DURATION_MS   15000
#define CONNECT_TIMEOUT_MS 5000
#define TICK_INTERVAL_MS   250

/* Anker BLE GATT Service & Characteristics (standard RFC 4122 big-endian order) */
static const Uuid SVC_UUID = {
  0x8c, 0x85, 0x00, 0x01, 0x03, 0x02, 0x41, 0xc5,
  0xb4, 0x6e, 0xcf, 0x05, 0x7c, 0x56, 0x20, 0x25
};
static const Uuid CHR_UUIDS[2] = {
  /* CMD write characteristic: 8c850002-0302-41c5-b46e-cf057c562025 */
  { 0x8c, 0x85, 0x00, 0x02, 0x03, 0x02, 0x41, 0xc5,
    0xb4, 0x6e, 0xcf, 0x05, 0x7c, 0x56, 0x20, 0x25 },
  /* TEL notify characteristic: 8c850003-0302-41c5-b46e-cf057c562025 */
  { 0x8c, 0x85, 0x00, 0x03, 0x03, 0x02, 0x41, 0xc5,
    0xb4, 0x6e, 0xcf, 0x05, 0x7c, 0x56, 0x20, 0x25 },
};

enum {
  NP_0001 = 0,
  NP_0003,
  NP_0029,
  NP_0005,
  NP_0021,
  NP_PROOF,
  NP_AUTH,
};

enum {
  CIP_NONE = 0,
  CIP_GCM,
  CIP_ECDH,
  CIP_LEGACY,
  CIP_ACCOUNT,
};

typedef struct {
  uint16_t opcode;
  uint8_t width;
  uint32_t value;
} setter_job_t;

typedef struct {
  anker_ble_state_t state;
  anker_ble_update_cb_t on_update;
  bool api_open;
  bool want_auto_connect;
  bool pending_action_after_consent;
  bool pending_was_scan;

  BLECentralAddress cur_addr;
  char cur_mac_str[18];
  char dev_name[36];
  char detail[40];
  int8_t rssi;
  uint16_t mtu;

  BLECentralCharacteristic cmd_chr;
  BLECentralCharacteristic tel_chr;
  uint8_t tel_props;

  /* Handshake & crypto state */
  bool gcm_hint;
  bool fam_gcm;
  uint8_t fam_try;
  bool neg_on;
  bool have_session;
  uint8_t cipher;
  uint8_t keylen;
  uint8_t cbc_cand;
  uint8_t np;

  uint8_t Z[32];
  uint8_t key[32];
  uint8_t iv[16];
  uint8_t peer[80];
  uint8_t peer_len;

  /* Transaction / TX state */
  bool write_inflight;
  bool awaiting_rsp;
  uint16_t want_op;
  bool check_nak;
  uint32_t deadline_ms;
  uint32_t pair_deadline_ms;
  uint32_t next_poll_ms;
  bool initial_poll_pending;
  bool poll_inflight;
  bool setter_inflight;

  /* Setter queue */
  setter_job_t sq[4];
  uint8_t sq_head;
  uint8_t sq_count;

  /* Frame buffers */
  anker_reasm_t reasm;
  uint8_t pt[180];
  uint8_t ct[220];
  uint8_t tx[244];
  uint8_t dec[640];
  uint8_t body[640];
  uint16_t body_len;

  /* Scan list */
  anker_scan_item_t scan_list[ANKER_SCAN_LIST_MAX];
  size_t scan_count;

  /* Telemetry */
  anker_c1000_state_t telemetry;

  /* Monotonic ms approximation via AppTimer ticks */
  AppTimer *timer;
  uint32_t now_ms;
} ble_ctx_t;

static ble_ctx_t s_ctx;

static void notify_ui(void) {
  if (s_ctx.on_update) {
    s_ctx.on_update();
  }
}

static void set_detail(const char *msg) {
  strncpy(s_ctx.detail, msg ? msg : "", sizeof(s_ctx.detail) - 1);
  s_ctx.detail[sizeof(s_ctx.detail) - 1] = 0;
}

static uint32_t anker_now_epoch(void) {
  time_t t = time(NULL);
  if (t > 1700000000L) {
    return (uint32_t)t;
  }
  return 1700000000u + (s_ctx.now_ms / 1000u);
}

static void reset_session_crypto(void) {
  s_ctx.have_session = false;
  s_ctx.neg_on = false;
  s_ctx.cipher = CIP_NONE;
  s_ctx.keylen = 0;
  s_ctx.cbc_cand = 0;
  s_ctx.write_inflight = false;
  s_ctx.awaiting_rsp = false;
  s_ctx.want_op = 0;
  s_ctx.check_nak = false;
  s_ctx.poll_inflight = false;
  s_ctx.setter_inflight = false;
  anker_reasm_reset(&s_ctx.reasm);
}

static bool seal_and_send(uint8_t ft, uint16_t op, const uint8_t *pt, size_t n,
                          uint16_t want_op, uint32_t timeout_ms, bool check_nak) {
  const uint8_t *pay = pt;
  size_t pn = n;
  bool enc = false;

  if (s_ctx.have_session) {
    int rc;
    if (s_ctx.cipher == CIP_GCM) {
      rc = anker_aes_gcm_encrypt(s_ctx.key, 16, s_ctx.iv, anker_aad(), 16,
                                 pt, n, s_ctx.ct, sizeof(s_ctx.ct));
    } else {
      size_t ol = 0;
      rc = anker_aes_cbc(true, s_ctx.key, s_ctx.keylen, s_ctx.iv,
                         pt, n, s_ctx.ct, sizeof(s_ctx.ct), &ol);
      if (rc >= 0) {
        rc = (int)ol;
      }
    }
    if (rc < 0) {
      return false;
    }
    pay = s_ctx.ct;
    pn = (size_t)rc;
    enc = true;
  } else if (s_ctx.neg_on) {
    int rc = anker_neg_encrypt(pt, n, s_ctx.ct, sizeof(s_ctx.ct));
    if (rc < 0) {
      return false;
    }
    pay = s_ctx.ct;
    pn = (size_t)rc;
    enc = true;
  }

  int fl = anker_frame_build(ft, op, enc, 0, pay, pn, s_ctx.tx, sizeof(s_ctx.tx));
  if (fl < 0) {
    return false;
  }

  uint16_t max_write = (s_ctx.mtu >= 23) ? (uint16_t)(s_ctx.mtu - 3) : 20;
  if (max_write > BLE_CENTRAL_VALUE_MAX_LENGTH - 2) {
    max_write = BLE_CENTRAL_VALUE_MAX_LENGTH - 2;
  }
  if ((uint16_t)fl > max_write) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Anker TX frame %d > MTU-3 %u", fl, (unsigned)max_write);
    set_detail("MTU too small");
    return false;
  }

  s_ctx.want_op = want_op;
  s_ctx.check_nak = check_nak;
  s_ctx.awaiting_rsp = (want_op != 0);
  s_ctx.deadline_ms = s_ctx.now_ms + timeout_ms;
  s_ctx.write_inflight = true;

  BLECentralStatus st = ble_central_gatt_write(s_ctx.cmd_chr, s_ctx.tx, (size_t)fl);
  if (st != BLECentralStatusOk) {
    s_ctx.write_inflight = false;
    s_ctx.awaiting_rsp = false;
    APP_LOG(APP_LOG_LEVEL_ERROR, "ble_central_gatt_write op=0x%04x err=%d", (unsigned)op, (int)st);
    return false;
  }
  return true;
}

static bool install_cbc_candidate(void) {
  const anker_creds_t *cr = anker_creds_get();
  while (s_ctx.cbc_cand < 3) {
    if (s_ctx.cbc_cand == 0) {
      size_t kl = 0, ivl = 0;
      if (anker_derive_keys(s_ctx.Z, ANKER_MODE_ECDH, s_ctx.key, &kl, s_ctx.iv, &ivl) == 0) {
        s_ctx.keylen = (uint8_t)kl;
        s_ctx.cipher = CIP_ECDH;
        s_ctx.have_session = true;
        return true;
      }
      s_ctx.cbc_cand++;
      continue;
    }
    if (s_ctx.cbc_cand == 1) {
      size_t kl = 0, ivl = 0;
      if (anker_derive_keys(s_ctx.Z, ANKER_MODE_ECDH_LEGACY, s_ctx.key, &kl, s_ctx.iv, &ivl) == 0) {
        s_ctx.keylen = (uint8_t)kl;
        s_ctx.cipher = CIP_LEGACY;
        s_ctx.have_session = true;
        return true;
      }
      s_ctx.cbc_cand++;
      continue;
    }
    if (cr->user_id[0] && anker_derive_account_key(cr->user_id, s_ctx.key, s_ctx.iv) == 0) {
      s_ctx.keylen = 32;
      s_ctx.cipher = CIP_ACCOUNT;
      s_ctx.have_session = true;
      return true;
    }
    return false;
  }
  return false;
}

static void send_neg_step(void);

static void enter_streaming(void) {
  s_ctx.state = ANKER_BLE_STREAMING;
  s_ctx.awaiting_rsp = false;
  s_ctx.want_op = 0;
  s_ctx.poll_inflight = false;
  s_ctx.setter_inflight = false;
  s_ctx.initial_poll_pending = true;
  s_ctx.next_poll_ms = s_ctx.now_ms;
  set_detail(anker_ble_cipher_str());
  APP_LOG(APP_LOG_LEVEL_INFO, "Anker streaming cipher=%s", anker_ble_cipher_str());
  notify_ui();
}

static void family_fail(const char *why) {
  reset_session_crypto();
  if (s_ctx.fam_try == 0) {
    s_ctx.fam_try = 1;
    s_ctx.fam_gcm = !s_ctx.fam_gcm;
    s_ctx.neg_on = s_ctx.fam_gcm;
    s_ctx.np = NP_0001;
    set_detail(s_ctx.fam_gcm ? "Retry GCM..." : "Retry CBC...");
    notify_ui();
    send_neg_step();
    return;
  }
  set_detail(why ? why : "Handshake failed");
  s_ctx.state = ANKER_BLE_ERROR;
  ble_central_disconnect();
  notify_ui();
}

static void send_neg_step(void) {
  if (s_ctx.state != ANKER_BLE_NEGOTIATING) {
    return;
  }
  const anker_creds_t *cr = anker_creds_get();
  uint32_t now = anker_now_epoch();
  uint8_t ep[4], ep2[4], tzv[4];
  anker_le32(now, ep);
  anker_le32(now + 2u, ep2);
  anker_le32((uint32_t)(-cr->tz_offset_sec), tzv);

  int off = 0;
  if (s_ctx.np == NP_0001) {
    set_detail(s_ctx.fam_gcm ? "Neg 1/6 (GCM)" : "Neg 1/6 (CBC)");
    off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, ep, 4);
    if (!s_ctx.fam_gcm && off >= 0) {
      static const char cid[] = "pebble-c1000";
      off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA2,
                               (const uint8_t *)cid, sizeof(cid) - 1);
    }
    if (off < 0 || !seal_and_send(FT_ZX, 0x0001, s_ctx.pt, (size_t)off, 0x0801, 4000, false)) {
      family_fail("0x0001 TX err");
    }
    notify_ui();
    return;
  }
  if (s_ctx.np == NP_0003) {
    static const uint8_t a3[] = { 0x20 };
    static const uint8_t a4[] = { 0x00, 0xF0 };
    set_detail("Neg 2/6");
    off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, ep, 4);
    if (off >= 0) off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA3, a3, 1);
    if (off >= 0) off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA4, a4, 2);
    if (off < 0 || !seal_and_send(FT_ZX, 0x0003, s_ctx.pt, (size_t)off, 0x0803, 4000, false)) {
      family_fail("0x0003 TX err");
    }
    notify_ui();
    return;
  }
  if (s_ctx.np == NP_0029) {
    set_detail("Neg 3/6 (Info)");
    off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, ep, 4);
    if (off >= 0 && cr->user_id[0]) {
      off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA2,
                               (const uint8_t *)cr->user_id, strlen(cr->user_id));
    }
    if (off < 0 || !seal_and_send(FT_ZX, 0x0029, s_ctx.pt, (size_t)off, 0x0829, 4000, false)) {
      family_fail("0x0029 TX err");
    }
    notify_ui();
    return;
  }
  if (s_ctx.np == NP_0005) {
    static const uint8_t a3[] = { 0x20 };
    static const uint8_t a4[] = { 0x29, 0x01 };
    static const uint8_t a5[] = { 0x44 };
    static const uint8_t a6[] = { 0x02 };
    set_detail("Neg 4/6 (Params)");
    off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, ep, 4);
    if (off >= 0) off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA3, a3, 1);
    if (off >= 0) off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA4, a4, 2);
    if (off >= 0) off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA5, a5, 1);
    if (off >= 0 && s_ctx.fam_gcm) {
      off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA6, a6, 1);
    }
    if (off < 0 || !seal_and_send(FT_ZX, 0x0005, s_ctx.pt, (size_t)off, 0x0805, 4000, false)) {
      family_fail("0x0005 TX err");
    }
    notify_ui();
    return;
  }
  if (s_ctx.np == NP_0021) {
    if (anker_creds_ensure_key() != 0) {
      family_fail("Keygen failed");
      return;
    }
    cr = anker_creds_get();
    set_detail("ECDH Key Exch...");
    off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, cr->pub_xy, 64);
    if (off < 0 || !seal_and_send(FT_ZX, 0x0021, s_ctx.pt, (size_t)off, 0x0821, 9000, false)) {
      family_fail("0x0021 TX err");
    }
    notify_ui();
    return;
  }
  if (s_ctx.np == NP_PROOF) {
    set_detail("Verify Cipher...");
    if (s_ctx.fam_gcm) {
      off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, ep2, 4);
      if (off >= 0) off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA3, tzv, 4);
      if (off >= 0 && cr->tz_str[0]) {
        off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA5,
                                 (const uint8_t *)cr->tz_str, strlen(cr->tz_str));
      }
      if (off < 0 || !seal_and_send(FT_ZX, 0x0022, s_ctx.pt, (size_t)off, 0x0822, 5000, true)) {
        family_fail("0x0022 TX err");
      }
    } else {
      if (!s_ctx.have_session && !install_cbc_candidate()) {
        family_fail("No CBC cipher");
        return;
      }
      static const uint8_t sel = 0x21;
      off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, &sel, 1);
      if (off < 0 || !seal_and_send(FT_CH, 0x0040, s_ctx.pt, (size_t)off, 0x0840, 5000, false)) {
        family_fail("0x0040 probe err");
      }
    }
    notify_ui();
    return;
  }
  if (s_ctx.np == NP_AUTH) {
    if (!cr->user_id[0]) {
      enter_streaming();
      return;
    }
    set_detail("Auth User ID...");
    off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), 0, 0xA1, ep2, 4);
    if (off >= 0) {
      off = anker_tlv_put_bare(s_ctx.pt, sizeof(s_ctx.pt), (size_t)off, 0xA2,
                               (const uint8_t *)cr->user_id, strlen(cr->user_id));
    }
    if (off < 0 || !seal_and_send(FT_ZX, 0x0027, s_ctx.pt, (size_t)off, 0x0827, 5000, false)) {
      family_fail("0x0027 TX err");
    }
    notify_ui();
    return;
  }
}

static bool extract_peer_pubkey(const uint8_t *body, size_t len) {
  const uint8_t *p = body;
  size_t left = len;
  anker_tlv_item_t it;
  while (anker_tlv_neg_next(&p, &left, &it) == 1) {
    if (it.tag == 0xA1 && it.val && it.val_len >= 64) {
      size_t m = it.val_len > sizeof(s_ctx.peer) ? sizeof(s_ctx.peer) : it.val_len;
      memcpy(s_ctx.peer, it.val, m);
      s_ctx.peer_len = (uint8_t)m;
      return true;
    }
  }
  return false;
}

static uint32_t extract_pair_timeout_s(const uint8_t *body, size_t len) {
  const uint8_t *p = body;
  size_t left = len;
  anker_tlv_item_t it;
  while (anker_tlv_neg_next(&p, &left, &it) == 1) {
    if (it.tag == 0xA1 && it.uval >= 10 && it.uval <= 600) {
      return it.uval;
    }
  }
  return 120;
}

static bool compute_ecdh_secret(void) {
  const anker_creds_t *cr = anker_creds_get();
  uint8_t peer65[65];
  if (s_ctx.peer_len >= 65 && s_ctx.peer[0] == 0x04) {
    memcpy(peer65, s_ctx.peer, 65);
  } else if (s_ctx.peer_len >= 64) {
    peer65[0] = 0x04;
    memcpy(peer65 + 1, s_ctx.peer, 64);
  } else {
    return false;
  }
  AppCryptoStatus st = app_crypto_p256_ecdh(cr->priv, peer65, s_ctx.Z);
  if (st != AppCryptoStatusOk) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "app_crypto_p256_ecdh err=%d", (int)st);
    if (st == AppCryptoStatusTooOften) {
      set_detail("Crypto rate limit");
    } else if (st == AppCryptoStatusNotSupported) {
      set_detail("No app_crypto FW");
    } else {
      set_detail("ECDH failed");
    }
    return false;
  }
  return true;
}

static void on_neg_response(uint8_t status) {
  if (s_ctx.check_nak && anker_nak_poison(s_ctx.body, s_ctx.body_len)) {
    family_fail("NAK poison");
    return;
  }

  if (s_ctx.np == NP_AUTH) {
    if (status == 0) {
      if (s_ctx.state == ANKER_BLE_PAIR_WAIT) {
        vibes_short_pulse();
      }
      enter_streaming();
      return;
    }
    /* Non-zero status on 0x0027 -> device requires physical button press confirmation! */
    if (s_ctx.state != ANKER_BLE_PAIR_WAIT) {
      uint32_t wait_s = extract_pair_timeout_s(s_ctx.body, s_ctx.body_len);
      s_ctx.state = ANKER_BLE_PAIR_WAIT;
      s_ctx.pair_deadline_ms = s_ctx.now_ms + wait_s * 1000u;
      s_ctx.awaiting_rsp = true;
      s_ctx.want_op = 0x0827;
      s_ctx.deadline_ms = s_ctx.pair_deadline_ms;
      set_detail("Press C1000 button!");
      vibes_double_pulse();
      notify_ui();
      return;
    }
    /* Duplicate prompt while still waiting: keep listening */
    s_ctx.awaiting_rsp = true;
    s_ctx.want_op = 0x0827;
    return;
  }

  if (status != 0) {
    if (s_ctx.np == NP_PROOF && !s_ctx.fam_gcm) {
      s_ctx.have_session = false;
      s_ctx.cbc_cand++;
      if (install_cbc_candidate()) {
        send_neg_step();
        return;
      }
    }
    family_fail("Neg status err");
    return;
  }

  if (s_ctx.np == NP_0029) {
    /* Optional device info (serial in 0xA4) */
    const uint8_t *p = s_ctx.body;
    size_t left = s_ctx.body_len;
    anker_tlv_item_t it;
    while (anker_tlv_neg_next(&p, &left, &it) == 1) {
      if (it.tag == 0xA4 && it.val && it.val_len > 0) {
        size_t n = it.val_len < sizeof(s_ctx.telemetry.serial_number) - 1
                       ? it.val_len
                       : sizeof(s_ctx.telemetry.serial_number) - 1;
        memcpy(s_ctx.telemetry.serial_number, it.val, n);
        s_ctx.telemetry.serial_number[n] = 0;
      }
    }
    s_ctx.np = NP_0005;
    send_neg_step();
    return;
  }

  if (s_ctx.np == NP_0021) {
    if (!extract_peer_pubkey(s_ctx.body, s_ctx.body_len) || !compute_ecdh_secret()) {
      family_fail("ECDH key err");
      return;
    }
    if (s_ctx.fam_gcm) {
      size_t kl = 0, ivl = 0;
      anker_derive_keys(s_ctx.Z, ANKER_MODE_GCM, s_ctx.key, &kl, s_ctx.iv, &ivl);
      s_ctx.keylen = (uint8_t)kl;
      s_ctx.cipher = CIP_GCM;
      s_ctx.have_session = true;
    } else {
      s_ctx.cbc_cand = 0;
      s_ctx.have_session = false;
    }
    s_ctx.np = NP_PROOF;
    send_neg_step();
    return;
  }

  if (s_ctx.np == NP_PROOF) {
    if (!s_ctx.fam_gcm) {
      bool ok = s_ctx.body_len >= 2 && (s_ctx.body[0] >= 0xA0 || s_ctx.body[0] == 0x00);
      if (!ok) {
        s_ctx.have_session = false;
        s_ctx.cbc_cand++;
        if (install_cbc_candidate()) {
          send_neg_step();
          return;
        }
        family_fail("CBC probe failed");
        return;
      }
      /* Decode the probe 0x0840 telemetry immediately too! */
      anker_c1000_decode_telemetry(s_ctx.body, s_ctx.body_len, 0x0840,
                                   (uint32_t)time(NULL), &s_ctx.telemetry);
    }
    s_ctx.np = NP_AUTH;
    send_neg_step();
    return;
  }

  s_ctx.np++;
  send_neg_step();
}

static void pump_stream(void) {
  if (s_ctx.state != ANKER_BLE_STREAMING || s_ctx.write_inflight || s_ctx.awaiting_rsp) {
    return;
  }

  if (s_ctx.sq_count > 0) {
    setter_job_t job = s_ctx.sq[s_ctx.sq_head];
    int n = anker_c1000_build_setter(job.width, job.value, anker_now_epoch(),
                                     s_ctx.pt, sizeof(s_ctx.pt));
    if (n > 0 && seal_and_send(FT_CH, job.opcode, s_ctx.pt, (size_t)n,
                               (uint16_t)(job.opcode | 0x0800), 4000, false)) {
      s_ctx.setter_inflight = true;
      return;
    }
    /* Drop malformed job */
    s_ctx.sq_head = (uint8_t)((s_ctx.sq_head + 1) % 4);
    s_ctx.sq_count--;
    return;
  }

  if (s_ctx.initial_poll_pending || (int32_t)(s_ctx.now_ms - s_ctx.next_poll_ms) >= 0) {
    s_ctx.initial_poll_pending = false;
    int n = anker_c1000_build_poll(anker_now_epoch(), s_ctx.pt, sizeof(s_ctx.pt));
    if (n > 0 && seal_and_send(FT_CH, 0x0040, s_ctx.pt, (size_t)n, 0x0840, 5000, false)) {
      s_ctx.poll_inflight = true;
    } else {
      const anker_creds_t *cr = anker_creds_get();
      s_ctx.next_poll_ms = s_ctx.now_ms + (uint32_t)cr->poll_sec * 1000u;
    }
  }
}

/* ---- BLECentral Event Handlers ---- */

static void prv_scan_report(const BLECentralAdvertisement *adv, void *ctx) {
  (void)ctx;
  if (!adv || !adv->connectable) {
    return;
  }
  anker_adv_t parsed;
  if (!anker_adv_parse_raw(adv->data, adv->length, adv->address.bytes, &parsed)) {
    return;
  }

  /* Update or insert in scan list */
  size_t slot = s_ctx.scan_count;
  for (size_t i = 0; i < s_ctx.scan_count; i++) {
    if (memcmp(s_ctx.scan_list[i].addr.bytes, adv->address.bytes, 6) == 0) {
      slot = i;
      break;
    }
  }
  if (slot < ANKER_SCAN_LIST_MAX) {
    s_ctx.scan_list[slot].addr = adv->address;
    s_ctx.scan_list[slot].rssi = adv->rssi;
    s_ctx.scan_list[slot].adv = parsed;
    if (slot == s_ctx.scan_count) {
      s_ctx.scan_count++;
    }
  }

  notify_ui();

  if (s_ctx.want_auto_connect) {
    const anker_creds_t *cr = anker_creds_get();
    bool match = false;
    if (cr->has_target_mac) {
      match = (memcmp(cr->target_mac, adv->address.bytes, 6) == 0);
    } else {
      match = parsed.is_pps;
    }
    if (match) {
      s_ctx.want_auto_connect = false;
      s_ctx.rssi = adv->rssi;
      ble_central_scan_stop();
      anker_ble_connect_addr(&adv->address, parsed.gcm_hint,
                             parsed.model_name[0] ? parsed.model_name : "SOLIX C1000");
    }
  }
}

static void prv_scan_done(BLECentralScanDoneReason reason, void *ctx) {
  (void)ctx;
  if (s_ctx.state == ANKER_BLE_SCANNING) {
    s_ctx.state = ANKER_BLE_IDLE;
    if (s_ctx.scan_count == 0) {
      set_detail(reason == BLECentralScanDoneBluetoothOff ? "BT is off" : "No Anker found");
    } else {
      set_detail("Scan complete");
    }
    notify_ui();
  }
}

static void prv_connected(const BLECentralConnectionInfo *info, void *ctx) {
  (void)ctx;
  s_ctx.mtu = info ? info->mtu : 23;
  s_ctx.state = ANKER_BLE_DISCOVERING;
  set_detail("Discovering GATT...");
  notify_ui();

  BLECentralStatus st = ble_central_gatt_discover(&SVC_UUID, CHR_UUIDS, 2);
  if (st != BLECentralStatusOk) {
    set_detail("Discover failed");
    s_ctx.state = ANKER_BLE_ERROR;
    ble_central_disconnect();
    notify_ui();
  }
}

static void prv_discover_done(BLECentralStatus status, const BLECentralDiscovered *disc,
                              size_t count, void *ctx) {
  (void)ctx;
  BLECentralConnectionInfo info;
  if (ble_central_get_connection_info(&info)) {
    s_ctx.mtu = info.mtu;
  }

  if (status != BLECentralStatusOk || count < 2 ||
      disc[0].characteristic == BLE_CENTRAL_CHARACTERISTIC_INVALID ||
      disc[1].characteristic == BLE_CENTRAL_CHARACTERISTIC_INVALID) {
    set_detail("Anker GATT missing");
    s_ctx.state = ANKER_BLE_ERROR;
    ble_central_disconnect();
    notify_ui();
    return;
  }

  s_ctx.cmd_chr = disc[0].characteristic;
  s_ctx.tel_chr = disc[1].characteristic;
  s_ctx.tel_props = disc[1].properties;

  BLECentralSubscribeMode mode = BLECentralSubscribeNotify;
  if (!(s_ctx.tel_props & BLECentralPropertyNotify) &&
      (s_ctx.tel_props & BLECentralPropertyIndicate)) {
    mode = BLECentralSubscribeIndicate;
  }

  set_detail("Subscribing...");
  BLECentralStatus st = ble_central_gatt_subscribe(s_ctx.tel_chr, mode);
  if (st != BLECentralStatusOk) {
    set_detail("Subscribe failed");
    s_ctx.state = ANKER_BLE_ERROR;
    ble_central_disconnect();
    notify_ui();
  }
}

static void prv_subscribe_done(BLECentralCharacteristic chr, BLECentralStatus status, void *ctx) {
  (void)chr;
  (void)ctx;
  if (status != BLECentralStatusOk) {
    set_detail("Sub error");
    s_ctx.state = ANKER_BLE_ERROR;
    ble_central_disconnect();
    notify_ui();
    return;
  }

  /* Begin Anker ECDH handshake! */
  reset_session_crypto();
  s_ctx.state = ANKER_BLE_NEGOTIATING;
  s_ctx.fam_try = 0;
  s_ctx.fam_gcm = s_ctx.gcm_hint;
  s_ctx.neg_on = s_ctx.fam_gcm;
  s_ctx.np = NP_0001;
  notify_ui();
  send_neg_step();
}

static void prv_write_done(BLECentralCharacteristic chr, BLECentralStatus status, void *ctx) {
  (void)chr;
  (void)ctx;
  s_ctx.write_inflight = false;
  if (status != BLECentralStatusOk) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "GATT write_done err=%d", (int)status);
    if (s_ctx.state == ANKER_BLE_NEGOTIATING) {
      family_fail("GATT write err");
    } else if (s_ctx.state == ANKER_BLE_STREAMING) {
      s_ctx.awaiting_rsp = false;
      s_ctx.poll_inflight = false;
      s_ctx.setter_inflight = false;
    }
  }
}

static void prv_value(BLECentralCharacteristic chr, const uint8_t *data, size_t length, void *ctx) {
  (void)chr;
  (void)ctx;
  anker_frame_t f;
  if (!anker_frame_parse(data, length, &f) || !f.checksum_ok) {
    return;
  }

  const uint8_t *pay = NULL;
  int pn = anker_reasm_push(&s_ctx.reasm, &f, &pay);
  if (pn <= 0 || !pay) {
    return;
  }
  if ((size_t)pn > sizeof(s_ctx.dec)) {
    pn = (int)sizeof(s_ctx.dec);
  }
  memcpy(s_ctx.dec, pay, (size_t)pn);

  int outn = pn;
  bool opaque = false;
  if (f.encrypted) {
    if (s_ctx.have_session) {
      if (s_ctx.cipher == CIP_GCM) {
        outn = anker_aes_gcm_decrypt(s_ctx.key, 16, s_ctx.iv, s_ctx.dec, (size_t)pn,
                                     s_ctx.body, sizeof(s_ctx.body));
      } else {
        size_t ol = 0;
        int rc = anker_aes_cbc(false, s_ctx.key, s_ctx.keylen, s_ctx.iv,
                               s_ctx.dec, (size_t)pn, s_ctx.body, sizeof(s_ctx.body), &ol);
        outn = (rc < 0) ? -1 : (int)ol;
      }
    } else if (s_ctx.neg_on) {
      outn = anker_neg_decrypt(s_ctx.dec, (size_t)pn, s_ctx.body, sizeof(s_ctx.body));
    } else {
      opaque = true;
      memcpy(s_ctx.body, s_ctx.dec, (size_t)pn);
      outn = pn;
    }
  } else {
    memcpy(s_ctx.body, s_ctx.dec, (size_t)pn);
    outn = pn;
  }

  if (outn < 0) {
    return;
  }
  s_ctx.body_len = (uint16_t)outn;

  uint8_t status = 0;
  if (!opaque && f.is_response && s_ctx.body_len >= 1) {
    status = s_ctx.body[0];
    memmove(s_ctx.body, s_ctx.body + 1, (size_t)s_ctx.body_len - 1);
    s_ctx.body_len--;
  }

  if ((s_ctx.state == ANKER_BLE_NEGOTIATING || s_ctx.state == ANKER_BLE_PAIR_WAIT) &&
      s_ctx.awaiting_rsp && f.opcode == s_ctx.want_op) {
    s_ctx.awaiting_rsp = false;
    s_ctx.want_op = 0;
    on_neg_response(status);
    return;
  }

  if (s_ctx.state == ANKER_BLE_STREAMING) {
    if (s_ctx.awaiting_rsp && f.opcode == s_ctx.want_op) {
      s_ctx.awaiting_rsp = false;
      s_ctx.want_op = 0;
      if (s_ctx.setter_inflight) {
        s_ctx.setter_inflight = false;
        if (s_ctx.sq_count > 0) {
          s_ctx.sq_head = (uint8_t)((s_ctx.sq_head + 1) % 4);
          s_ctx.sq_count--;
        }
        /* Trigger a quick poll to read back updated settings */
        s_ctx.next_poll_ms = s_ctx.now_ms + 400u;
      } else if (s_ctx.poll_inflight) {
        s_ctx.poll_inflight = false;
        const anker_creds_t *cr = anker_creds_get();
        s_ctx.next_poll_ms = s_ctx.now_ms + (uint32_t)cr->poll_sec * 1000u;
      }
    }

    if (f.opcode == 0x0840 || f.opcode == 0x0402) {
      if (anker_c1000_decode_telemetry(s_ctx.body, s_ctx.body_len, f.opcode,
                                       (uint32_t)time(NULL), &s_ctx.telemetry) > 0) {
        notify_ui();
      }
    }
    pump_stream();
  }
}

static void prv_disconnected(BLECentralDisconnectReason reason, void *ctx) {
  (void)ctx;
  reset_session_crypto();
  s_ctx.cmd_chr = BLE_CENTRAL_CHARACTERISTIC_INVALID;
  s_ctx.tel_chr = BLE_CENTRAL_CHARACTERISTIC_INVALID;
  if (s_ctx.state != ANKER_BLE_ERROR) {
    s_ctx.state = ANKER_BLE_IDLE;
    switch (reason) {
      case BLECentralDisconnectReasonLocal:          set_detail("Disconnected"); break;
      case BLECentralDisconnectReasonRemote:         set_detail("C1000 closed link"); break;
      case BLECentralDisconnectReasonLost:           set_detail("Out of range"); break;
      case BLECentralDisconnectReasonConnectTimeout: set_detail("Connect timeout"); break;
      case BLECentralDisconnectReasonBluetoothOff:   set_detail("BT is off"); break;
      case BLECentralDisconnectReasonIdle:           set_detail("Idle timeout"); break;
      case BLECentralDisconnectReasonBudget:         set_detail("BLE budget used"); break;
      default:                                       set_detail("Link dropped"); break;
    }
  }
  notify_ui();
}

static void prv_session_free(void *ctx) {
  (void)ctx;
  if (s_ctx.state == ANKER_BLE_NO_CONSENT && s_ctx.pending_action_after_consent) {
    s_ctx.pending_action_after_consent = false;
    if (s_ctx.pending_was_scan) {
      anker_ble_scan_start(s_ctx.want_auto_connect);
    } else {
      anker_ble_connect_target();
    }
  }
}

static const BLECentralHandlers s_ble_handlers = {
  .scan_report = prv_scan_report,
  .scan_done = prv_scan_done,
  .connected = prv_connected,
  .disconnected = prv_disconnected,
  .discover_done = prv_discover_done,
  .write_done = prv_write_done,
  .subscribe_done = prv_subscribe_done,
  .value = prv_value,
  .session_free = prv_session_free,
};

static bool ensure_api_open(bool was_scan) {
  if (s_ctx.api_open) {
    return true;
  }
  BLECentralStatus st = ble_central_open(&s_ble_handlers, NULL);
  if (st == BLECentralStatusOk) {
    s_ctx.api_open = true;
    return true;
  }
  if (st == BLECentralStatusNoConsent) {
    s_ctx.state = ANKER_BLE_NO_CONSENT;
    s_ctx.pending_action_after_consent = true;
    s_ctx.pending_was_scan = was_scan;
    set_detail("Allow BT on watch");
    notify_ui();
    return false;
  }
  if (st == BLECentralStatusNotSupported) {
    s_ctx.state = ANKER_BLE_UNSUPPORTED;
    set_detail("Needs wristla FW");
    notify_ui();
    return false;
  }
  s_ctx.state = ANKER_BLE_ERROR;
  snprintf(s_ctx.detail, sizeof(s_ctx.detail), "BLE open err %d", (int)st);
  notify_ui();
  return false;
}

static void prv_tick(void *data) {
  (void)data;
  s_ctx.now_ms += TICK_INTERVAL_MS;
  s_ctx.timer = app_timer_register(TICK_INTERVAL_MS, prv_tick, NULL);

  if (s_ctx.state == ANKER_BLE_NEGOTIATING && s_ctx.awaiting_rsp) {
    if ((int32_t)(s_ctx.now_ms - s_ctx.deadline_ms) >= 0) {
      s_ctx.awaiting_rsp = false;
      if (s_ctx.np == NP_PROOF && !s_ctx.fam_gcm) {
        s_ctx.have_session = false;
        s_ctx.cbc_cand++;
        if (install_cbc_candidate()) {
          send_neg_step();
          return;
        }
      }
      family_fail("Handshake timeout");
      return;
    }
  } else if (s_ctx.state == ANKER_BLE_PAIR_WAIT) {
    if ((int32_t)(s_ctx.now_ms - s_ctx.pair_deadline_ms) >= 0) {
      set_detail("Pairing timed out");
      s_ctx.state = ANKER_BLE_ERROR;
      ble_central_disconnect();
      notify_ui();
      return;
    }
    /* Refresh countdown on UI every ~1s */
    if ((s_ctx.now_ms % 1000u) == 0) {
      notify_ui();
    }
  } else if (s_ctx.state == ANKER_BLE_STREAMING) {
    if (s_ctx.awaiting_rsp && (int32_t)(s_ctx.now_ms - s_ctx.deadline_ms) >= 0) {
      s_ctx.awaiting_rsp = false;
      s_ctx.want_op = 0;
      if (s_ctx.setter_inflight) {
        s_ctx.setter_inflight = false;
        if (s_ctx.sq_count > 0) {
          s_ctx.sq_head = (uint8_t)((s_ctx.sq_head + 1) % 4);
          s_ctx.sq_count--;
        }
      }
      if (s_ctx.poll_inflight) {
        s_ctx.poll_inflight = false;
        const anker_creds_t *cr = anker_creds_get();
        s_ctx.next_poll_ms = s_ctx.now_ms + (uint32_t)cr->poll_sec * 1000u;
      }
    }
    pump_stream();
  }
}

/* ---- Public API ---- */

void anker_ble_init(anker_ble_update_cb_t on_update) {
  memset(&s_ctx, 0, sizeof(s_ctx));
  s_ctx.on_update = on_update;
  s_ctx.rssi = 127;
  s_ctx.mtu = 23;
  strncpy(s_ctx.dev_name, "SOLIX C1000", sizeof(s_ctx.dev_name) - 1);
  set_detail("Ready");
  s_ctx.timer = app_timer_register(TICK_INTERVAL_MS, prv_tick, NULL);
}

void anker_ble_deinit(void) {
  if (s_ctx.timer) {
    app_timer_cancel(s_ctx.timer);
    s_ctx.timer = NULL;
  }
  if (s_ctx.api_open) {
    ble_central_close();
    s_ctx.api_open = false;
  }
}

void anker_ble_scan_start(bool auto_connect) {
  s_ctx.want_auto_connect = auto_connect;
  if (!ensure_api_open(true)) {
    return;
  }
  if (s_ctx.state == ANKER_BLE_STREAMING || s_ctx.state == ANKER_BLE_NEGOTIATING ||
      s_ctx.state == ANKER_BLE_DISCOVERING || s_ctx.state == ANKER_BLE_CONNECTING ||
      s_ctx.state == ANKER_BLE_PAIR_WAIT) {
    ble_central_disconnect();
  }
  s_ctx.scan_count = 0;
  BLECentralStatus st = ble_central_scan_start(SCAN_DURATION_MS);
  if (st == BLECentralStatusOk) {
    s_ctx.state = ANKER_BLE_SCANNING;
    set_detail("Scanning Anker...");
  } else {
    s_ctx.state = ANKER_BLE_ERROR;
    snprintf(s_ctx.detail, sizeof(s_ctx.detail), "Scan err %d", (int)st);
  }
  notify_ui();
}

void anker_ble_scan_stop(void) {
  if (s_ctx.api_open && s_ctx.state == ANKER_BLE_SCANNING) {
    ble_central_scan_stop();
  }
}

void anker_ble_connect_addr(const BLECentralAddress *addr, bool gcm_hint, const char *model_hint) {
  if (!addr) {
    return;
  }
  if (!ensure_api_open(false)) {
    return;
  }
  if (s_ctx.state == ANKER_BLE_SCANNING) {
    ble_central_scan_stop();
  }
  s_ctx.cur_addr = *addr;
  anker_format_mac(addr->bytes, s_ctx.cur_mac_str);
  s_ctx.gcm_hint = gcm_hint;
  if (model_hint && model_hint[0]) {
    strncpy(s_ctx.dev_name, model_hint, sizeof(s_ctx.dev_name) - 1);
    s_ctx.dev_name[sizeof(s_ctx.dev_name) - 1] = 0;
  }
  reset_session_crypto();
  s_ctx.sq_count = 0;
  s_ctx.sq_head = 0;

  BLECentralStatus st = ble_central_connect(addr, CONNECT_TIMEOUT_MS);
  if (st == BLECentralStatusOk) {
    s_ctx.state = ANKER_BLE_CONNECTING;
    set_detail("Connecting...");
  } else if (st == BLECentralStatusNoBudget) {
    s_ctx.state = ANKER_BLE_ERROR;
    set_detail("Search budget empty");
  } else {
    s_ctx.state = ANKER_BLE_ERROR;
    snprintf(s_ctx.detail, sizeof(s_ctx.detail), "Conn err %d", (int)st);
  }
  notify_ui();
}

void anker_ble_connect_target(void) {
  const anker_creds_t *cr = anker_creds_get();
  if (cr->has_target_mac) {
    BLECentralAddress a;
    memcpy(a.bytes, cr->target_mac, 6);
    a.type = cr->target_addr_type;
    /* C1000 (A1761) negotiates AES-128-GCM first (with automatic CBC fallback). */
    anker_ble_connect_addr(&a, true, "SOLIX C1000");
  } else {
    anker_ble_scan_start(true);
  }
}

void anker_ble_disconnect(void) {
  if (s_ctx.api_open) {
    ble_central_scan_stop();
    ble_central_disconnect();
  }
  reset_session_crypto();
  s_ctx.state = ANKER_BLE_IDLE;
  set_detail("Disconnected");
  notify_ui();
}

void anker_ble_poll_now(void) {
  if (s_ctx.state == ANKER_BLE_STREAMING) {
    s_ctx.next_poll_ms = s_ctx.now_ms;
    pump_stream();
  }
}

bool anker_ble_send_setter(uint16_t opcode, uint8_t width, uint32_t value) {
  if (s_ctx.state != ANKER_BLE_STREAMING || s_ctx.sq_count >= 4) {
    return false;
  }
  uint8_t idx = (uint8_t)((s_ctx.sq_head + s_ctx.sq_count) % 4);
  s_ctx.sq[idx].opcode = opcode;
  s_ctx.sq[idx].width = width;
  s_ctx.sq[idx].value = value;
  s_ctx.sq_count++;
  pump_stream();
  return true;
}

anker_ble_state_t anker_ble_get_state(void) { return s_ctx.state; }

const char *anker_ble_state_str(void) {
  switch (s_ctx.state) {
    case ANKER_BLE_IDLE:        return "Disconnected";
    case ANKER_BLE_NO_CONSENT:  return "Need BT Allow";
    case ANKER_BLE_UNSUPPORTED: return "No BLE API";
    case ANKER_BLE_SCANNING:    return "Scanning";
    case ANKER_BLE_CONNECTING:  return "Connecting";
    case ANKER_BLE_DISCOVERING: return "GATT Init";
    case ANKER_BLE_NEGOTIATING: return "Handshake";
    case ANKER_BLE_PAIR_WAIT:   return "Press Button";
    case ANKER_BLE_STREAMING:   return "Connected";
    case ANKER_BLE_ERROR:       return "Error";
    default:                    return "?";
  }
}

const char *anker_ble_status_detail(void) { return s_ctx.detail; }

const char *anker_ble_cipher_str(void) {
  switch (s_ctx.cipher) {
    case CIP_GCM:     return "AES-128-GCM";
    case CIP_ECDH:    return "AES-256-CBC";
    case CIP_LEGACY:  return "AES-128-CBC";
    case CIP_ACCOUNT: return "Account-CBC";
    default:          return "--";
  }
}

const char *anker_ble_device_name(void) { return s_ctx.dev_name; }
const char *anker_ble_device_mac(void)  { return s_ctx.cur_mac_str; }
int8_t anker_ble_get_rssi(void)         { return s_ctx.rssi; }
uint16_t anker_ble_get_mtu(void)        { return s_ctx.mtu; }

uint32_t anker_ble_pair_remaining_s(void) {
  if (s_ctx.state != ANKER_BLE_PAIR_WAIT) {
    return 0;
  }
  int32_t rem = (int32_t)(s_ctx.pair_deadline_ms - s_ctx.now_ms);
  return rem > 0 ? (uint32_t)(rem / 1000) : 0;
}

const anker_c1000_state_t *anker_ble_telemetry(void) { return &s_ctx.telemetry; }
size_t anker_ble_scan_count(void) { return s_ctx.scan_count; }
const anker_scan_item_t *anker_ble_scan_item(size_t idx) {
  return (idx < s_ctx.scan_count) ? &s_ctx.scan_list[idx] : NULL;
}
