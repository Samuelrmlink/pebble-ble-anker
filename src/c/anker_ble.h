#pragma once

#include "anker_adv.h"
#include "anker_c1000.h"
#include "sdk_compat/wristla_compat.h"
#include <stdbool.h>
#include <stdint.h>

#define ANKER_SCAN_LIST_MAX 8

typedef enum {
  ANKER_BLE_IDLE = 0,
  ANKER_BLE_NO_CONSENT,
  ANKER_BLE_UNSUPPORTED,
  ANKER_BLE_SCANNING,
  ANKER_BLE_CONNECTING,
  ANKER_BLE_DISCOVERING,
  ANKER_BLE_NEGOTIATING,
  ANKER_BLE_PAIR_WAIT,   /* Waiting for physical button press on C1000 */
  ANKER_BLE_STREAMING,
  ANKER_BLE_ERROR,
} anker_ble_state_t;

typedef struct {
  BLECentralAddress addr;
  int8_t rssi;
  anker_adv_t adv;
} anker_scan_item_t;

typedef void (*anker_ble_update_cb_t)(void);

void anker_ble_init(anker_ble_update_cb_t on_update);
void anker_ble_deinit(void);

/* Start scanning for nearby Anker devices (auto_connect=true connects to target/first C1000). */
void anker_ble_scan_start(bool auto_connect);
void anker_ble_scan_stop(void);

/* Direct connect to a known address (or current configured target). */
void anker_ble_connect_addr(const BLECentralAddress *addr, bool gcm_hint, const char *model_hint);
void anker_ble_connect_target(void);
void anker_ble_disconnect(void);

/* Queue a full 0x0040 status poll immediately. */
void anker_ble_poll_now(void);

/* Queue a C1000 setter write (opcode from anker_c1000_setter_op_t, width 1/2/4). */
bool anker_ble_send_setter(uint16_t opcode, uint8_t width, uint32_t value);

/* State inspection for UI */
anker_ble_state_t anker_ble_get_state(void);
const char *anker_ble_state_str(void);
const char *anker_ble_status_detail(void);
const char *anker_ble_cipher_str(void);
const char *anker_ble_device_name(void);
const char *anker_ble_device_mac(void);
int8_t anker_ble_get_rssi(void);
uint16_t anker_ble_get_mtu(void);
uint32_t anker_ble_pair_remaining_s(void);

const anker_c1000_state_t *anker_ble_telemetry(void);
size_t anker_ble_scan_count(void);
const anker_scan_item_t *anker_ble_scan_item(size_t idx);
