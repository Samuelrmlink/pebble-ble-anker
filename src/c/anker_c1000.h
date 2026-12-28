#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Anker SOLIX C1000 (A1761) Telemetry State (merged from 0x0840 full & 0x0402 live reports). */
typedef struct {
  bool valid;
  uint32_t report_count;
  uint32_t last_update_s;

  /* Battery & BMS */
  uint8_t battery_pct;           /* 0xC1 */
  uint8_t battery_pct_minor;     /* 0xC2 */
  bool sub_battery_present;      /* 0xC5 */
  int16_t bms_temp_major_c;      /* 0xBD */
  int16_t bms_temp_minor_c;      /* 0xBE */
  uint8_t bms_state_major;       /* 0xBF: 0=idle, 1=discharging, 2=charging */
  uint8_t bms_state_minor;       /* 0xC0 */
  uint8_t charge_source_state;   /* 0xBC: 0=none, 1=DC/solar, 2=AC */
  uint16_t remaining_tenths_h;   /* 0xA4: tenths of hours (e.g. 145 = 14.5h) */

  /* Totals & Input / Charging */
  uint16_t total_input_w;        /* 0xAF */
  uint16_t total_output_w;       /* 0xB0 */
  uint16_t ac_input_w;           /* 0xA5 */
  uint16_t solar_input_w;        /* 0xAE (DC / solar charging speed) */
  bool ac_cable_plugged;         /* 0xB2 */
  uint16_t ac_charge_limit_w;    /* 0xD1 (AC charge speed limit W) */
  bool ultra_fast_charging;      /* 0xE5 */
  bool have_settings;            /* true once 0x0840 full settings block seen */

  /* AC Inverter & Output */
  bool ac_output_enabled;        /* 0xD7 (0x0840) / 0xBB (0x0402) */
  uint16_t ac_output_w;          /* 0xA6 */
  uint16_t ac_frequency_hz;      /* 0xDA */
  uint32_t ac_countdown_s;       /* 0xA2 */
  uint16_t inverter_wait_time;   /* 0xD4 */
  uint16_t inverter_fw;          /* 0xB5 */
  bool smart_ac_output;          /* 0xF8[1] == 2 */

  /* DC / Car Output */
  bool car_output_enabled;       /* 0xD8 (0x0840) / 0xCC (0x0402) */
  uint8_t car1_work_state;       /* 0xCC */
  uint16_t car1_output_w;        /* 0xAD */
  uint32_t car_countdown_s;      /* 0xA3 */
  bool car_power_saving;         /* 0xF8[0] == 2 */

  /* Individual USB Ports (2x USB-C PD + 4x USB-A) */
  uint16_t pd1_output_w;         /* 0xA7 */
  uint16_t pd2_output_w;         /* 0xA8 */
  uint16_t usb1_output_w;        /* 0xA9 */
  uint16_t usb2_output_w;        /* 0xAA */
  uint16_t usb3_output_w;        /* 0xAB */
  uint16_t usb4_output_w;        /* 0xAC */
  uint8_t pd1_work_state;        /* 0xC6 */
  uint8_t pd2_work_state;        /* 0xC7 */
  uint8_t usb1_work_state;       /* 0xC8 */
  uint8_t usb2_work_state;       /* 0xC9 */
  uint8_t usb3_work_state;       /* 0xCA */
  uint8_t usb4_work_state;       /* 0xCB */

  /* Display, Timeouts, Limits & Faults */
  bool screen_enabled;           /* 0xDE */
  uint8_t lcd_brightness;        /* 0xD9: 1=Low, 2=Mid, 3=High (0x80=Mid) */
  uint8_t ambient_light;         /* 0xDC: 0=Off,1=Low,2=Mid,3=High,4=SOS */
  uint8_t temp_unit;             /* 0xDD: 0=C, 1=F */
  uint16_t device_timeout_min;   /* 0xD2 */
  uint16_t screen_timeout_s;     /* 0xD3 */
  uint8_t power_saving_mode;     /* 0xDB */
  bool output_port_memory;       /* 0xF7 bit 0 */
  uint8_t voltage_type;          /* 0xF9 */
  uint16_t firmware_version;     /* 0xBA */
  uint16_t sub_package_version;  /* 0xB9 */
  uint16_t fault_major;          /* 0xCF */
  uint16_t fault_minor;          /* 0xCD */
  uint16_t device_error_code;    /* 0xCE */
  char serial_number[32];        /* 0xD0 */
  char work_limits_major[24];    /* 0xD5 */
  char work_limits_minor[24];    /* 0xD6 */
} anker_c1000_state_t;

/* C1000 Setter opcodes (FT = 0x0F). */
typedef enum {
  ANKER_SET_AC_COUNTDOWN_S    = 0x0042, /* u32 */
  ANKER_SET_CAR_COUNTDOWN_S   = 0x0043, /* u32 */
  ANKER_SET_AC_CHARGE_POWER_W = 0x0044, /* u16: 100..1300 */
  ANKER_SET_DEVICE_TIMEOUT    = 0x0045, /* u16 minutes */
  ANKER_SET_SCREEN_TIMEOUT    = 0x0046, /* u16 seconds */
  ANKER_SET_AC_OUTPUT         = 0x004A, /* u8: 0/1 */
  ANKER_SET_CAR_OUTPUT        = 0x004B, /* u8: 0/1 */
  ANKER_SET_LCD_BRIGHTNESS    = 0x004C, /* u8: 1..3 */
  ANKER_SET_AMBIENT_LIGHT     = 0x004F, /* u8: 0..4 */
  ANKER_SET_TEMP_UNIT         = 0x0050, /* u8: 0=C, 1=F */
  ANKER_SET_SCREEN_ENABLED    = 0x0052, /* u8: 0/1 */
  ANKER_SET_ULTRA_FAST        = 0x005E, /* u8: 0/1 */
  ANKER_SET_CAR_POWER_SAVING  = 0x0076, /* u8: 0/1 */
  ANKER_SET_SMART_AC          = 0x0077, /* u8: 0/1 */
  ANKER_SET_PORT_MEMORY       = 0x0079, /* u8: 0/1 */
} anker_c1000_setter_op_t;

/* Decode a 0x0840 (full) or 0x0402 (live) decrypted TLV body into `st`.
 * Returns number of TLV items decoded. */
int anker_c1000_decode_telemetry(const uint8_t *body, size_t len,
                                 uint16_t opcode, uint32_t now_s,
                                 anker_c1000_state_t *st);

/* Build 0x0040 poll payload (a1=0x21 + fe=epoch). */
int anker_c1000_build_poll(uint32_t epoch, uint8_t *out, size_t cap);

/* Build C1000 setter payload (a1=0x21, a2=typed scalar, fe=typed epoch).
 * width: 1=u8, 2=u16, 4=u32. */
int anker_c1000_build_setter(uint8_t width, uint32_t value, uint32_t epoch,
                             uint8_t *out, size_t cap);

/* Human-readable helpers */
const char *anker_bms_state_str(uint8_t s);
const char *anker_charge_src_str(uint8_t s);
const char *anker_port_state_str(uint8_t s, uint16_t watts);
const char *anker_ambient_str(uint8_t s);
const char *anker_brightness_str(uint8_t s);
void anker_format_remaining(uint16_t tenths_h, char *buf, size_t cap);
void anker_format_temp(int16_t temp_c, uint8_t unit_pref, uint8_t dev_unit, char *buf, size_t cap);
void anker_format_timer(uint32_t sec, char *buf, size_t cap);
